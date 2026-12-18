package main

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"math"
	"net"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

const (
	fileMapRead  = 0x0004
	acpiStubNote = "ACPI static (install PawnIO or run HWiNFO/LHM for live CPU temp)"
)

type cpuTempResult struct {
	TempC  *float64
	Source string
	Note   string
}

// ============================================================
// Tier 1: Hardware Monitor Shared Memory Parsers
// ============================================================

func readSharedMemBytes(name string, maxBytes int) ([]byte, bool) {
	u16, err := syscall.UTF16PtrFromString(name)
	if err != nil {
		return nil, false
	}
	hMap, _, _ := procOpenFileMappingW.Call(fileMapRead, 0, uintptr(unsafe.Pointer(u16)))
	if hMap == 0 {
		return nil, false
	}
	defer procCloseHandle.Call(hMap)

	// Map entire shared memory region and query exact size via VirtualQuery.
	viewAddr, _, _ := procMapViewOfFile.Call(hMap, fileMapRead, 0, 0, 0)
	if viewAddr == 0 {
		return nil, false
	}
	defer procUnmapViewOfFile.Call(viewAddr)

	regionSize := queryMappedSize(viewAddr)
	if regionSize == 0 {
		return nil, false
	}
	if maxBytes > 0 && regionSize > uintptr(maxBytes) {
		regionSize = uintptr(maxBytes)
	}
	// Copy out of Windows native mapped view via RtlMoveMemory to avoid uintptr->unsafe.Pointer vet warnings.
	dst := make([]byte, regionSize)
	procRtlMoveMemory.Call(uintptr(unsafe.Pointer(&dst[0])), viewAddr, regionSize)
	return dst, true
}

var (
	procVirtualQuery  = modKernel32.NewProc("VirtualQuery")
	procRtlMoveMemory = modNtdll.NewProc("RtlMoveMemory")
)

type memoryBasicInfo struct {
	BaseAddress       uintptr
	AllocationBase    uintptr
	AllocationProtect uint32
	PartitionId       uint16
	_                 uint16
	RegionSize        uintptr
	State             uint32
	Protect           uint32
	Type              uint32
	_                 uint32
}

func queryMappedSize(addr uintptr) uintptr {
	var mbi memoryBasicInfo
	r, _, _ := procVirtualQuery.Call(addr, uintptr(unsafe.Pointer(&mbi)), unsafe.Sizeof(mbi))
	if r == 0 {
		return 0
	}
	return mbi.RegionSize
}

func probeSharedMemoryTemp() (cpuTempResult, bool) {
	// 1a. HWiNFO64 Shared Memory
	if data, ok := readSharedMemBytes(`Global\HWiNFO_SENS_SM2`, 4*1024*1024); ok {
		if temp, found := parseHWiNFOBuffer(data); found {
			return cpuTempResult{TempC: round1Ptr(temp), Source: "hwinfo", Note: "HWiNFO shared memory"}, true
		}
	}
	// 1b. Core Temp Shared Memory
	for _, name := range []string{`CoreTempMappingObject`, `Global\CoreTempMappingObject`} {
		if data, ok := readSharedMemBytes(name, 8192); ok {
			if temp, found := parseCoreTempBuffer(data); found {
				return cpuTempResult{TempC: round1Ptr(temp), Source: "coretemp", Note: "Core Temp shared memory"}, true
			}
		}
	}
	// 1c. MSI Afterburner Shared Memory
	for _, name := range []string{`MAHMSharedMemory`, `Global\MAHMSharedMemory`} {
		if data, ok := readSharedMemBytes(name, 1024*1024); ok {
			if temp, found := parseAfterburnerBuffer(data); found {
				return cpuTempResult{TempC: round1Ptr(temp), Source: "afterburner", Note: "MSI Afterburner shared memory"}, true
			}
		}
	}
	// 1d. AIDA64 Shared Memory XML
	for _, name := range []string{`AIDA64_SensorValues`, `Global\AIDA64_SensorValues`} {
		if data, ok := readSharedMemBytes(name, 512*1024); ok {
			if temp, found := parseAIDA64Buffer(data); found {
				return cpuTempResult{TempC: round1Ptr(temp), Source: "aida64", Note: "AIDA64 shared memory"}, true
			}
		}
	}
	return cpuTempResult{}, false
}

func cpuTempLabelPriority(label string) int {
	l := strings.ToLower(strings.TrimSpace(label))
	if l == "" || strings.Contains(l, "gpu") || strings.Contains(l, "drive") || strings.Contains(l, "nvme") || strings.Contains(l, "dimm") || strings.Contains(l, "pch") || strings.Contains(l, "vrm") || strings.Contains(l, "ambient") || strings.Contains(l, "distance to tjmax") || strings.Contains(l, "throttl") {
		return 0
	}
	switch {
	case strings.Contains(l, "cpu package"):
		return 100
	case strings.Contains(l, "tctl/tdie") || strings.Contains(l, "tdie") || strings.Contains(l, "tctl"):
		return 95
	case strings.Contains(l, "core max") || strings.Contains(l, "cpu (enhanced)") || strings.Contains(l, "cpu die"):
		return 90
	case strings.Contains(l, "core average") || strings.Contains(l, "cpu temperature") || l == "cpu":
		return 85
	case strings.Contains(l, "core #0") || strings.Contains(l, "core 0"):
		return 70
	case strings.Contains(l, "cpu"):
		return 60
	default:
		return 0
	}
}

func isPlausibleTempC(c float64) bool {
	return !math.IsNaN(c) && !math.IsInf(c, 0) && c >= 5.0 && c <= 125.0
}

// parseHWiNFOBuffer parses packed HWiNFO_SENSORS_SHARED_MEM2 layout.
func parseHWiNFOBuffer(data []byte) (float64, bool) {
	if len(data) < 44 {
		return 0, false
	}
	// "HWiS" = 0x53695748 little-endian
	sig := binary.LittleEndian.Uint32(data[0:4])
	if sig != 0x53695748 {
		return 0, false
	}
	readOff := binary.LittleEndian.Uint32(data[32:36])
	readSize := binary.LittleEndian.Uint32(data[36:40])
	readNum := binary.LittleEndian.Uint32(data[40:44])
	if readSize < 292 || readNum == 0 || readNum > 10000 {
		return 0, false
	}

	bestPrio := 0
	bestTemp := 0.0
	for i := uint32(0); i < readNum; i++ {
		off := uint64(readOff) + uint64(i)*uint64(readSize)
		if off+292 > uint64(len(data)) {
			break
		}
		rec := data[off : off+292]
		tReading := binary.LittleEndian.Uint32(rec[0:4])
		if tReading != 1 { // SENSOR_TYPE_TEMP = 1
			continue
		}
		labelOrig := cStringBytes(rec[12:140])
		labelUser := cStringBytes(rec[140:268])
		val := math.Float64frombits(binary.LittleEndian.Uint64(rec[284:292]))
		if !isPlausibleTempC(val) {
			continue
		}
		prio := cpuTempLabelPriority(labelOrig)
		if p2 := cpuTempLabelPriority(labelUser); p2 > prio {
			prio = p2
		}
		if prio > bestPrio {
			bestPrio = prio
			bestTemp = val
		}
	}
	return bestTemp, bestPrio > 0
}

// parseCoreTempBuffer parses CoreTempMappingObject layout.
func parseCoreTempBuffer(data []byte) (float64, bool) {
	if len(data) < 2686 {
		return 0, false
	}
	coreCnt := binary.LittleEndian.Uint32(data[1536:1540])
	if coreCnt == 0 || coreCnt > 256 {
		return 0, false
	}
	isF := data[2684] != 0
	isDelta := data[2685] != 0

	maxTemp := -999.0
	found := false
	for i := uint32(0); i < coreCnt; i++ {
		raw := math.Float32frombits(binary.LittleEndian.Uint32(data[1544+i*4 : 1548+i*4]))
		t := float64(raw)
		if isDelta {
			tjIdx := i
			if tjIdx >= 128 {
				tjIdx = 0
			}
			tjMax := float64(binary.LittleEndian.Uint32(data[1024+tjIdx*4 : 1028+tjIdx*4]))
			if tjMax > 0 {
				t = tjMax - t
			}
		}
		if isF {
			t = (t - 32.0) * 5.0 / 9.0
		}
		if isPlausibleTempC(t) {
			if !found || t > maxTemp {
				maxTemp = t
				found = true
			}
		}
	}
	return maxTemp, found
}

// parseAfterburnerTempUnit checks MSI Afterburner szSrcUnits / szLocalizedSrcUnits
// (which may use Windows-1252 0xB0 degree byte, GBK 0xA1 0xE6 '℃', UTF-8 °/℃/℉, or plain C/F).
func parseAfterburnerTempUnit(units ...string) (isTemp bool, isFahrenheit bool) {
	for _, raw := range units {
		b := bytes.TrimSpace([]byte(raw))
		if len(b) == 0 {
			continue
		}
		// Check raw single-byte / ANSI / GBK encodings before strings.ToLower (which replaces invalid UTF-8 with U+FFFD).
		if bytes.Equal(b, []byte{0xB0, 'C'}) || bytes.Equal(b, []byte{0xB0, 'c'}) || bytes.Equal(b, []byte{0xA1, 0xE6}) {
			return true, false
		}
		if bytes.Equal(b, []byte{0xB0, 'F'}) || bytes.Equal(b, []byte{0xB0, 'f'}) {
			return true, true
		}
		u := strings.ToLower(string(b))
		switch u {
		case "c", "°c", "℃", "deg c", "celsius":
			return true, false
		case "f", "°f", "℉", "deg f", "fahrenheit":
			return true, true
		}
		if strings.HasSuffix(u, "°c") || strings.Contains(u, "℃") {
			return true, false
		}
		if strings.HasSuffix(u, "°f") || strings.Contains(u, "℉") {
			return true, true
		}
	}
	return false, false
}

// parseAfterburnerBuffer parses MSI Afterburner MAHMSharedMemory layout.
func parseAfterburnerBuffer(data []byte) (float64, bool) {
	if len(data) < 32 {
		return 0, false
	}
	sig := binary.LittleEndian.Uint32(data[0:4])
	if sig != 0x4D41484D { // "MAHM"
		return 0, false
	}
	hdrSize := binary.LittleEndian.Uint32(data[8:12])
	numEntries := binary.LittleEndian.Uint32(data[12:16])
	entrySize := binary.LittleEndian.Uint32(data[16:20])
	if entrySize < 1304 || numEntries == 0 || numEntries > 2048 {
		return 0, false
	}
	bestPrio := 0
	bestTemp := 0.0
	for i := uint32(0); i < numEntries; i++ {
		off := uint64(hdrSize) + uint64(i)*uint64(entrySize)
		if off+1304 > uint64(len(data)) {
			break
		}
		rec := data[off : off+1304]
		srcUnits := cStringBytes(rec[260:520])
		locUnits := cStringBytes(rec[780:1040])
		isTemp, isF := parseAfterburnerTempUnit(srcUnits, locUnits)
		if !isTemp {
			continue
		}
		name := cStringBytes(rec[0:260])
		val := float64(math.Float32frombits(binary.LittleEndian.Uint32(rec[1300:1304])))
		if isF {
			val = (val - 32.0) * 5.0 / 9.0
		}
		if !isPlausibleTempC(val) {
			continue
		}
		prio := cpuTempLabelPriority(name)
		if prio > bestPrio {
			bestPrio = prio
			bestTemp = val
		}
	}
	return bestTemp, bestPrio > 0
}

var (
	reAIDAEntry = regexp.MustCompile(`<temp>.*?<id>([^<]+)</id>.*?<value>([0-9]+(?:[.,][0-9]+)?)</value>.*?</temp>`)
	reTempNum   = regexp.MustCompile(`(-?[0-9]+(?:[.,][0-9]+)?)`)
)

// parseAIDA64Buffer parses AIDA64_SensorValues ANSI XML shared memory.
func parseAIDA64Buffer(data []byte) (float64, bool) {
	text := cStringBytes(data)
	if text == "" {
		return 0, false
	}
	matches := reAIDAEntry.FindAllStringSubmatch(text, -1)
	bestPrio := 0
	bestTemp := 0.0
	for _, m := range matches {
		id := strings.ToUpper(strings.TrimSpace(m[1]))
		valStr := strings.ReplaceAll(m[2], ",", ".")
		val, err := strconv.ParseFloat(valStr, 64)
		if err != nil || !isPlausibleTempC(val) {
			continue
		}
		prio := 0
		switch id {
		case "TCPUPKG":
			prio = 100
		case "TCPUDIE":
			prio = 95
		case "TCPU":
			prio = 90
		default:
			if strings.HasPrefix(id, "TCC-") || strings.HasPrefix(id, "TCPU") {
				prio = 70
			}
		}
		if prio > bestPrio {
			bestPrio = prio
			bestTemp = val
		}
	}
	return bestTemp, bestPrio > 0
}

// ============================================================
// Tier 2: LibreHardwareMonitor / OpenHardwareMonitor HTTP JSON
// ============================================================

type lhmNode struct {
	Text     string    `json:"Text"`
	Value    string    `json:"Value"`
	Type     string    `json:"Type"`
	SensorId string    `json:"SensorId"`
	Children []lhmNode `json:"Children"`
}

func parseLHMJSON(body []byte) (cpuTemp *float64, gpuTemp *float64) {
	var root lhmNode
	if err := json.Unmarshal(body, &root); err != nil {
		return nil, nil
	}
	bestCPUPrio := 0
	bestCPUTemp := 0.0
	bestGPUPrio := 0
	bestGPUTemp := 0.0

	var walk func(n lhmNode, inTempGroup bool, inGPU bool, inCPU bool)
	walk = func(n lhmNode, inTempGroup bool, inGPU bool, inCPU bool) {
		txtLower := strings.ToLower(n.Text)
		sidLower := strings.ToLower(n.SensorId)

		nextTemp := inTempGroup || txtLower == "temperatures" || strings.EqualFold(n.Type, "Temperature") || strings.Contains(sidLower, "/temperature/")
		nextGPU := inGPU || strings.Contains(txtLower, "nvidia") || strings.Contains(txtLower, "radeon") || strings.Contains(txtLower, "geforce") || strings.Contains(txtLower, "intel arc") || strings.Contains(sidLower, "/gpu-")
		nextCPU := inCPU || strings.Contains(txtLower, "intel core") || strings.Contains(txtLower, "amd ryzen") || strings.Contains(txtLower, "xeon") || strings.Contains(sidLower, "/intelcpu/") || strings.Contains(sidLower, "/amdcpu/")

		if nextTemp && len(n.Children) == 0 && n.Value != "" {
			if m := reTempNum.FindStringSubmatch(n.Value); len(m) == 2 {
				vStr := strings.ReplaceAll(m[1], ",", ".")
				if val, err := strconv.ParseFloat(vStr, 64); err == nil && isPlausibleTempC(val) {
					if nextGPU && !nextCPU {
						prio := 50
						if strings.Contains(txtLower, "gpu core") {
							prio = 100
						} else if strings.Contains(txtLower, "hot spot") {
							prio = 70
						}
						if prio > bestGPUPrio {
							bestGPUPrio = prio
							bestGPUTemp = val
						}
					} else {
						prio := cpuTempLabelPriority(n.Text)
						if prio == 0 && nextCPU {
							prio = 55
						}
						if prio > bestCPUPrio {
							bestCPUPrio = prio
							bestCPUTemp = val
						}
					}
				}
			}
		}
		for _, ch := range n.Children {
			walk(ch, nextTemp, nextGPU, nextCPU)
		}
	}
	walk(root, false, false, false)

	if bestCPUPrio > 0 {
		cpuTemp = round1Ptr(bestCPUTemp)
	}
	if bestGPUPrio > 0 {
		gpuTemp = round1Ptr(bestGPUTemp)
	}
	return cpuTemp, gpuTemp
}

// ============================================================
// Tier 3: PDH ACPI Thermal Zone + Mandatory Static-Stub Filter
// ============================================================

var knownACPIStubTempsC = []float64{
	27.85, // 3010 (0x0BC2) — ASUS / Intel reference DSDT dummy constant
	27.90, // rounded 3010
	26.85, // 3000 (0x0BB8) — common BIOS dummy
	29.85, // 3030 — common BIOS dummy
	27.65, // 3008 (0x0BC0) — common BIOS dummy
	0.0,   // 2732 — uninitialized Kelvin
}

func isKnownACPIStubValue(tempC float64) bool {
	for _, stub := range knownACPIStubTempsC {
		if math.Abs(tempC-stub) <= 0.08 {
			return true
		}
	}
	return false
}

type acpiZoneTrack struct {
	MinC     float64
	MaxC     float64
	LastC    float64
	Samples  int
	Moved    bool
	KnownDef bool
}

// acpiStubFilter tracks ACPI thermal zones across ticks to reject static BIOS constants
// (like 3010 / 27.85°C on desktop boards) until a real >= 0.2°C change is observed.
type acpiStubFilter struct {
	zones map[string]*acpiZoneTrack
}

func newACPIStubFilter() *acpiStubFilter {
	return &acpiStubFilter{zones: make(map[string]*acpiZoneTrack)}
}

func (f *acpiStubFilter) Evaluate(readings []pdhThermalReading) (cpuTempResult, bool) {
	if len(readings) == 0 {
		return cpuTempResult{}, false
	}

	var bestMovedTemp float64
	hasMoved := false

	var bestNonStubTemp float64
	hasNonStub := false

	sawKnownStub := false

	for _, r := range readings {
		if !isPlausibleTempC(r.TempC) {
			continue
		}
		tr, ok := f.zones[r.ZoneName]
		if !ok {
			tr = &acpiZoneTrack{
				MinC:     r.TempC,
				MaxC:     r.TempC,
				LastC:    r.TempC,
				KnownDef: isKnownACPIStubValue(r.TempC),
			}
			f.zones[r.ZoneName] = tr
		}
		tr.Samples++
		tr.LastC = r.TempC
		if r.TempC < tr.MinC {
			tr.MinC = r.TempC
		}
		if r.TempC > tr.MaxC {
			tr.MaxC = r.TempC
		}
		if tr.MaxC-tr.MinC >= 0.2 {
			tr.Moved = true
		}

		if tr.Moved {
			if !hasMoved || r.TempC > bestMovedTemp {
				bestMovedTemp = r.TempC
				hasMoved = true
			}
		} else if tr.KnownDef {
			sawKnownStub = true
		} else {
			if !hasNonStub || r.TempC > bestNonStubTemp {
				bestNonStubTemp = r.TempC
				hasNonStub = true
			}
		}
	}

	if hasMoved {
		return cpuTempResult{
			TempC:  round1Ptr(bestMovedTemp),
			Source: "acpi-pdh",
			Note:   "ACPI thermal zone (live)",
		}, true
	}
	if hasNonStub {
		return cpuTempResult{
			TempC:  round1Ptr(bestNonStubTemp),
			Source: "acpi-pdh",
			Note:   "ACPI thermal zone",
		}, true
	}
	if sawKnownStub {
		return cpuTempResult{
			TempC:  nil,
			Source: "acpi-stub",
			Note:   acpiStubNote,
		}, true
	}
	return cpuTempResult{}, false
}

// ============================================================
// Tier 0: Direct PawnIO Signed Driver (Intel DTS / AMD Tctl)
// ============================================================

var (
	procCreateMutexW        = modKernel32.NewProc("CreateMutexW")
	procOpenMutexW          = modKernel32.NewProc("OpenMutexW")
	procWaitForSingleObject = modKernel32.NewProc("WaitForSingleObject")
	procReleaseMutex        = modKernel32.NewProc("ReleaseMutex")
)

func decodeIntelDTS(msrVal uint64, tjmax int) (float64, bool) {
	if ((msrVal >> 31) & 1) == 0 {
		return 0, false
	}
	delta := int((msrVal >> 16) & 0x7F)
	temp := float64(tjmax - delta)
	if !isPlausibleTempC(temp) {
		return 0, false
	}
	return temp, true
}

func decodeAMDTcon(reg uint32) (float64, bool) {
	temp := float64((reg>>21)&0x7FF) * 0.125
	if (reg & (1 << 19)) != 0 {
		temp -= 49.0
	}
	if !isPlausibleTempC(temp) {
		return 0, false
	}
	return temp, true
}

type pawnIOClient struct {
	dll      *syscall.LazyDLL
	hDev     uintptr
	hMutex   uintptr
	mode     int // 0=none, 1=intel-msr, 2=amd-fam17
	tjmax    int
	pOpen    *syscall.LazyProc
	pLoad    *syscall.LazyProc
	pExecute *syscall.LazyProc
	pClose   *syscall.LazyProc
}

func newPawnIOClient(cpuModel string) *pawnIOClient {
	if os.Getenv("WIN_HTOP_DISABLE_PAWNIO") == "1" {
		return nil
	}
	candidates := []string{
		filepath.Join(os.Getenv("ProgramFiles"), "PawnIO", "PawnIOLib.dll"),
		`C:\Program Files\PawnIO\PawnIOLib.dll`,
		"PawnIOLib.dll",
	}
	var dll *syscall.LazyDLL
	for _, p := range candidates {
		if p == "" {
			continue
		}
		d := syscall.NewLazyDLL(p)
		if err := d.Load(); err == nil {
			dll = d
			break
		}
	}
	if dll == nil {
		return nil
	}
	pc := &pawnIOClient{
		dll:      dll,
		pOpen:    dll.NewProc("pawnio_open"),
		pLoad:    dll.NewProc("pawnio_load"),
		pExecute: dll.NewProc("pawnio_execute"),
		pClose:   dll.NewProc("pawnio_close"),
	}
	if pc.pOpen.Find() != nil || pc.pLoad.Find() != nil || pc.pExecute.Find() != nil || pc.pClose.Find() != nil {
		return nil
	}
	isAMD := strings.Contains(strings.ToLower(cpuModel), "amd")
	if isAMD {
		if pc.tryAMD() || pc.tryIntel() {
			return pc
		}
	} else {
		if pc.tryIntel() || pc.tryAMD() {
			return pc
		}
	}
	return nil
}

func (p *pawnIOClient) execU64(h uintptr, fn string, in0 uint64) (uint64, bool) {
	fnBytes := append([]byte(fn), 0)
	inBuf := [1]uint64{in0}
	var outBuf [1]uint64
	var retSz uintptr
	hr, _, _ := p.pExecute.Call(
		h,
		uintptr(unsafe.Pointer(&fnBytes[0])),
		uintptr(unsafe.Pointer(&inBuf[0])),
		1,
		uintptr(unsafe.Pointer(&outBuf[0])),
		1,
		uintptr(unsafe.Pointer(&retSz)),
	)
	runtime.KeepAlive(fnBytes)
	runtime.KeepAlive(inBuf)
	if int32(hr) < 0 || retSz < 1 {
		return 0, false
	}
	return outBuf[0], true
}

func (p *pawnIOClient) tryIntel() bool {
	var h uintptr
	hr, _, _ := p.pOpen.Call(uintptr(unsafe.Pointer(&h)))
	if int32(hr) < 0 || h == 0 {
		return false
	}
	hrL, _, _ := p.pLoad.Call(h, uintptr(unsafe.Pointer(&pawnIOIntelMSRBin[0])), uintptr(len(pawnIOIntelMSRBin)))
	runtime.KeepAlive(pawnIOIntelMSRBin)
	if int32(hrL) < 0 {
		p.pClose.Call(h)
		return false
	}
	tjmax := 100
	if v, ok := p.execU64(h, "ioctl_read_msr", 0x1A2); ok {
		tj := int((v >> 16) & 0xFF)
		if tj >= 60 && tj <= 125 {
			tjmax = tj
		}
	}
	ok := false
	if v, e := p.execU64(h, "ioctl_read_msr", 0x1B1); e {
		_, ok = decodeIntelDTS(v, tjmax)
	}
	if !ok {
		if v, e := p.execU64(h, "ioctl_read_msr", 0x19C); e {
			_, ok = decodeIntelDTS(v, tjmax)
		}
	}
	if !ok {
		p.pClose.Call(h)
		return false
	}
	p.hDev = h
	p.mode = 1
	p.tjmax = tjmax
	return true
}

func (p *pawnIOClient) tryAMD() bool {
	var h uintptr
	hr, _, _ := p.pOpen.Call(uintptr(unsafe.Pointer(&h)))
	if int32(hr) < 0 || h == 0 {
		return false
	}
	hrL, _, _ := p.pLoad.Call(h, uintptr(unsafe.Pointer(&pawnIOAMDFam17Bin[0])), uintptr(len(pawnIOAMDFam17Bin)))
	runtime.KeepAlive(pawnIOAMDFam17Bin)
	if int32(hrL) < 0 {
		p.pClose.Call(h)
		return false
	}
	mName, _ := syscall.UTF16PtrFromString(`Global\Access_PCI`)
	mtx, _, _ := procCreateMutexW.Call(0, 0, uintptr(unsafe.Pointer(mName)))
	if mtx == 0 {
		mtx, _, _ = procOpenMutexW.Call(0x00100000, 0, uintptr(unsafe.Pointer(mName))) // SYNCHRONIZE
	}
	locked := false
	if mtx != 0 {
		if w, _, _ := procWaitForSingleObject.Call(mtx, 50); w == 0 {
			locked = true
		}
	}
	v, okExec := p.execU64(h, "ioctl_read_smn", 0x00059800)
	if locked {
		procReleaseMutex.Call(mtx)
	}
	_, okDec := decodeAMDTcon(uint32(v))
	if !okExec || !okDec {
		if mtx != 0 {
			procCloseHandle.Call(mtx)
		}
		p.pClose.Call(h)
		return false
	}
	p.hDev = h
	p.hMutex = mtx
	p.mode = 2
	return true
}

func (p *pawnIOClient) Poll() (cpuTempResult, bool) {
	if p == nil || p.hDev == 0 {
		return cpuTempResult{}, false
	}
	if p.mode == 1 {
		if v, ok := p.execU64(p.hDev, "ioctl_read_msr", 0x1B1); ok {
			if t, valid := decodeIntelDTS(v, p.tjmax); valid {
				return cpuTempResult{TempC: round1Ptr(t), Source: "pawnio-msr", Note: "Intel DTS (PawnIO)"}, true
			}
		}
		if v, ok := p.execU64(p.hDev, "ioctl_read_msr", 0x19C); ok {
			if t, valid := decodeIntelDTS(v, p.tjmax); valid {
				return cpuTempResult{TempC: round1Ptr(t), Source: "pawnio-msr", Note: "Intel DTS (PawnIO)"}, true
			}
		}
	} else if p.mode == 2 {
		locked := false
		if p.hMutex != 0 {
			if w, _, _ := procWaitForSingleObject.Call(p.hMutex, 50); w == 0 {
				locked = true
			}
		}
		v, ok := p.execU64(p.hDev, "ioctl_read_smn", 0x00059800)
		if locked {
			procReleaseMutex.Call(p.hMutex)
		}
		if ok {
			if t, valid := decodeAMDTcon(uint32(v)); valid {
				return cpuTempResult{TempC: round1Ptr(t), Source: "pawnio-smu", Note: "AMD Tctl (PawnIO)"}, true
			}
		}
	}
	return cpuTempResult{}, false
}

func (p *pawnIOClient) Close() {
	if p == nil {
		return
	}
	if p.hDev != 0 && p.pClose != nil {
		p.pClose.Call(p.hDev)
		p.hDev = 0
	}
	if p.hMutex != 0 {
		procCloseHandle.Call(p.hMutex)
		p.hMutex = 0
	}
}

// ============================================================
// Combined 5-Tier CPU Temperature Orchestrator
// ============================================================

type cpuTempCollector struct {
	pawnIO        *pawnIOClient
	acpiFilter    *acpiStubFilter
	lastShmProbe  time.Time
	shmActive     bool
	lastLHMCheck  time.Time
	cachedLHMCPU  *float64
	cachedLHMGPU  *float64
	lastACPIPoll  time.Time
	cachedACPIRes cpuTempResult
	hasCachedACPI bool
}

func newCPUTempCollector(cpuModel string) *cpuTempCollector {
	return &cpuTempCollector{
		pawnIO:     newPawnIOClient(cpuModel),
		acpiFilter: newACPIStubFilter(),
	}
}

func (c *cpuTempCollector) Close() {
	if c != nil && c.pawnIO != nil {
		c.pawnIO.Close()
		c.pawnIO = nil
	}
}

// fetchLocalLHMJSON performs a lightweight plaintext HTTP/1.0 GET to 127.0.0.1:8085/data.json
// using raw TCP so we avoid pulling Go's ~4.5 MB net/http + crypto/tls stack into win-metricsd.exe.
func fetchLocalLHMJSON(timeout time.Duration) ([]byte, bool) {
	conn, err := net.DialTimeout("tcp", "127.0.0.1:8085", timeout)
	if err != nil {
		return nil, false
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(timeout))
	req := "GET /data.json HTTP/1.0\r\nHost: 127.0.0.1:8085\r\nConnection: close\r\n\r\n"
	if _, err := conn.Write([]byte(req)); err != nil {
		return nil, false
	}
	buf := make([]byte, 2*1024*1024)
	n, _ := readAllBounded(conn, buf)
	if n <= 0 {
		return nil, false
	}
	raw := buf[:n]
	sep := bytes.Index(raw, []byte("\r\n\r\n"))
	if sep < 0 {
		return nil, false
	}
	if !bytes.HasPrefix(raw, []byte("HTTP/1.0 200")) && !bytes.HasPrefix(raw, []byte("HTTP/1.1 200")) {
		return nil, false
	}
	return raw[sep+4:], true
}

func (c *cpuTempCollector) Poll(pdh *pdhCollector, hasHWMonProc bool, now time.Time) (cpuTempResult, *float64) {
	// Tier 0: Direct PawnIO signed driver (<0.1 ms, real Intel DTS / AMD Tctl die temp)
	if res, ok := c.pawnIO.Poll(); ok {
		return res, c.cachedLHMGPU
	}

	// Tier 1: Shared Memory (<0.05 ms, non-admin). When inactive, re-probe every 2s so hot ticks stay fast.
	if c.shmActive || c.lastShmProbe.IsZero() || now.Sub(c.lastShmProbe) >= 2*time.Second {
		c.lastShmProbe = now
		if res, ok := probeSharedMemoryTemp(); ok {
			c.shmActive = true
			return res, c.cachedLHMGPU
		}
		c.shmActive = false
	}

	// Tier 2: LibreHardwareMonitor / OpenHardwareMonitor HTTP JSON (only if process running, cached 2s)
	if hasHWMonProc {
		if now.Sub(c.lastLHMCheck) >= 2*time.Second {
			c.lastLHMCheck = now
			c.cachedLHMCPU = nil
			c.cachedLHMGPU = nil
			if body, ok := fetchLocalLHMJSON(250 * time.Millisecond); ok && len(body) > 0 {
				c.cachedLHMCPU, c.cachedLHMGPU = parseLHMJSON(body)
			}
		}
		if c.cachedLHMCPU != nil {
			return cpuTempResult{
				TempC:  round1Ptr(*c.cachedLHMCPU),
				Source: "lhm-http",
				Note:   "LibreHardwareMonitor HTTP",
			}, c.cachedLHMGPU
		}
	} else {
		c.cachedLHMCPU = nil
		c.cachedLHMGPU = nil
	}

	// Tier 3: PDH ACPI Thermal Zone + mandatory static-stub detector (polled every 2s to avoid per-tick AML overhead)
	if pdh != nil {
		if !c.hasCachedACPI || now.Sub(c.lastACPIPoll) >= 2*time.Second {
			c.lastACPIPoll = now
			pdh.CollectThermal()
			readings := pdh.ReadThermalZones()
			if res, ok := c.acpiFilter.Evaluate(readings); ok {
				c.cachedACPIRes = res
				c.hasCachedACPI = true
			} else {
				c.hasCachedACPI = false
			}
		}
		if c.hasCachedACPI {
			return c.cachedACPIRes, c.cachedLHMGPU
		}
	}

	// Tier 4: Honest fallback
	return cpuTempResult{
		TempC:  nil,
		Source: "none",
		Note:   "No CPU temp sensor exposed (install PawnIO or run HWiNFO/LHM)",
	}, c.cachedLHMGPU
}

func readAllBounded(r interface{ Read([]byte) (int, error) }, dst []byte) (int, error) {
	total := 0
	for total < len(dst) {
		n, err := r.Read(dst[total:])
		total += n
		if err != nil {
			return total, err
		}
	}
	return total, nil
}
