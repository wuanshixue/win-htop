package main

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"unsafe"
)

type nvmlUtil struct {
	Gpu    uint32
	Memory uint32
}

type nvmlMem struct {
	Total uint64
	Free  uint64
	Used  uint64
}

type dxgiLUID struct {
	LowPart  uint32
	HighPart int32
}

type dxgiAdapterDesc1 struct {
	Description           [128]uint16
	VendorId              uint32
	DeviceId              uint32
	SubSysId              uint32
	Revision              uint32
	DedicatedVideoMemory  uintptr
	DedicatedSystemMemory uintptr
	SharedSystemMemory    uintptr
	AdapterLuid           dxgiLUID
	Flags                 uint32
}

type winGUID struct {
	Data1 uint32
	Data2 uint16
	Data3 uint16
	Data4 [8]byte
}

// IID_IDXGIFactory1 = {770aae78-f26f-4dba-a829-253c83d1b387}
var iidIDXGIFactory1 = winGUID{
	Data1: 0x770aae78,
	Data2: 0xf26f,
	Data3: 0x4dba,
	Data4: [8]byte{0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87},
}

type dxgiAdapterStatic struct {
	Available   bool
	Name        string
	Vendor      string
	Kind        string
	LUIDPrefix  string
	VRAMTotalMB float64
	SharedMB    float64
	NVMLIdx     int
}

type nvmlDeviceEntry struct {
	Handle uintptr
	Name   string
	Bound  bool
}

type gpuCollector struct {
	// Tier 1: NVML (multi-device)
	nvmlReady bool
	nvmlDLL   *syscall.LazyDLL
	nvmlDevs  []nvmlDeviceEntry

	pNvmlShutdown *syscall.LazyProc
	pNvmlGetUtil  *syscall.LazyProc
	pNvmlGetMem   *syscall.LazyProc
	pNvmlGetTemp  *syscall.LazyProc
	pNvmlGetPower *syscall.LazyProc
	pNvmlGetFan   *syscall.LazyProc

	// Tier 2: DXGI + PDH (+ optional AMD ADL2)
	dxgiList []dxgiAdapterStatic

	// Optional AMD ADL2 temp
	adlReady    bool
	adlCtx      uintptr
	adlAdapter  int32
	pAdlDestroy *syscall.LazyProc
	pAdlODNTemp *syscall.LazyProc
}

func classifyGPUKind(vendor string, dedicatedMB float64) string {
	if vendor == "intel" && dedicatedMB < 512.0 {
		return "integrated"
	}
	if vendor == "amd" && dedicatedMB <= 1024.0 {
		return "integrated"
	}
	if dedicatedMB < 256.0 {
		return "integrated"
	}
	return "discrete"
}

func bindDXGINVML(dxgi []dxgiAdapterStatic, nvml []nvmlDeviceEntry) {
	for i := range dxgi {
		dxgi[i].NVMLIdx = -1
	}
	for j := range nvml {
		nvml[j].Bound = false
	}
	// Pass 1: exact or substring name match for NVIDIA adapters
	for i := range dxgi {
		if dxgi[i].Vendor != "nvidia" {
			continue
		}
		dn := strings.ToLower(dxgi[i].Name)
		for j := range nvml {
			if nvml[j].Bound {
				continue
			}
			nn := strings.ToLower(nvml[j].Name)
			if dn == nn || strings.Contains(dn, nn) || strings.Contains(nn, dn) {
				dxgi[i].NVMLIdx = j
				nvml[j].Bound = true
				break
			}
		}
	}
	// Pass 2: assign remaining unbound NVML devices in order
	for i := range dxgi {
		if dxgi[i].Vendor != "nvidia" || dxgi[i].NVMLIdx >= 0 {
			continue
		}
		for j := range nvml {
			if !nvml[j].Bound {
				dxgi[i].NVMLIdx = j
				nvml[j].Bound = true
				break
			}
		}
	}
}

func newGPUCollector() *gpuCollector {
	g := &gpuCollector{}
	g.dxgiList = probeDXGIAdapters()
	g.initNVML()
	// Always init AMD ADL2 if any AMD adapter exists (including AMD iGPU + NVIDIA dGPU laptops).
	for _, ad := range g.dxgiList {
		if ad.Vendor == "amd" {
			g.initADL2()
			break
		}
	}
	return g
}

func (g *gpuCollector) NeedsPDHGPU() bool {
	if len(g.dxgiList) > 1 {
		return true
	}
	for _, ad := range g.dxgiList {
		if ad.NVMLIdx < 0 {
			return true
		}
	}
	return !g.nvmlReady && len(g.dxgiList) > 0
}

func (g *gpuCollector) Close() {
	if g.nvmlReady && g.pNvmlShutdown != nil {
		g.pNvmlShutdown.Call()
		g.nvmlReady = false
	}
	if g.adlReady && g.pAdlDestroy != nil && g.adlCtx != 0 {
		g.pAdlDestroy.Call(g.adlCtx)
		g.adlReady = false
		g.adlCtx = 0
	}
}

func (g *gpuCollector) initNVML() bool {
	if os.Getenv("WIN_HTOP_DISABLE_NVML") == "1" {
		return false
	}
	candidates := []string{
		`C:\Windows\System32\nvml.dll`,
		filepath.Join(os.Getenv("ProgramFiles"), "NVIDIA Corporation", "NVSMI", "nvml.dll"),
		"nvml.dll",
	}
	for _, path := range candidates {
		if path == "" {
			continue
		}
		dll := syscall.NewLazyDLL(path)
		if err := dll.Load(); err != nil {
			continue
		}
		pInit := dll.NewProc("nvmlInit_v2")
		pShut := dll.NewProc("nvmlShutdown")
		pCnt := dll.NewProc("nvmlDeviceGetCount_v2")
		pHnd := dll.NewProc("nvmlDeviceGetHandleByIndex_v2")
		pName := dll.NewProc("nvmlDeviceGetName")
		if pInit.Find() != nil || pHnd.Find() != nil {
			continue
		}
		if r, _, _ := pInit.Call(); r != 0 {
			continue
		}
		var count uint32
		if pCnt.Find() == nil {
			pCnt.Call(uintptr(unsafe.Pointer(&count)))
		}
		if count > 8 {
			count = 8
		}
		var devs []nvmlDeviceEntry
		for d := uint32(0); d < count; d++ {
			var dev uintptr
			if r, _, _ := pHnd.Call(uintptr(d), uintptr(unsafe.Pointer(&dev))); r != 0 || dev == 0 {
				continue
			}
			name := "NVIDIA GPU"
			if pName.Find() == nil {
				var nb [96]byte
				if r, _, _ := pName.Call(dev, uintptr(unsafe.Pointer(&nb[0])), uintptr(len(nb))); r == 0 {
					if s := cStringBytes(nb[:]); s != "" {
						name = s
					}
				}
			}
			devs = append(devs, nvmlDeviceEntry{Handle: dev, Name: name})
		}
		if len(devs) == 0 {
			if pShut.Find() == nil {
				pShut.Call()
			}
			return false
		}
		g.nvmlReady = true
		g.nvmlDLL = dll
		g.nvmlDevs = devs
		g.pNvmlShutdown = pShut
		g.pNvmlGetUtil = dll.NewProc("nvmlDeviceGetUtilizationRates")
		g.pNvmlGetMem = dll.NewProc("nvmlDeviceGetMemoryInfo")
		g.pNvmlGetTemp = dll.NewProc("nvmlDeviceGetTemperature")
		g.pNvmlGetPower = dll.NewProc("nvmlDeviceGetPowerUsage")
		g.pNvmlGetFan = dll.NewProc("nvmlDeviceGetFanSpeed")
		bindDXGINVML(g.dxgiList, g.nvmlDevs)
		return true
	}
	return false
}

func cStringBytes(b []byte) string {
	for i, c := range b {
		if c == 0 {
			return strings.TrimSpace(string(b[:i]))
		}
	}
	return strings.TrimSpace(string(b))
}

func vendorNameFromPCI(vendorID uint32) string {
	switch vendorID {
	case 0x10DE:
		return "nvidia"
	case 0x1002, 0x1022:
		return "amd"
	case 0x8086:
		return "intel"
	default:
		return "unknown"
	}
}

func comVTableFn(obj unsafe.Pointer, index uintptr) uintptr {
	vtable := *(*unsafe.Pointer)(obj)
	return *(*uintptr)(unsafe.Add(vtable, index*unsafe.Sizeof(uintptr(0))))
}

func probeDXGIAdapters() []dxgiAdapterStatic {
	dll := syscall.NewLazyDLL("dxgi.dll")
	if err := dll.Load(); err != nil {
		return nil
	}
	pCreate := dll.NewProc("CreateDXGIFactory1")
	if pCreate.Find() != nil {
		return nil
	}
	var factory unsafe.Pointer
	hr, _, _ := pCreate.Call(uintptr(unsafe.Pointer(&iidIDXGIFactory1)), uintptr(unsafe.Pointer(&factory)))
	if hr != 0 || factory == nil {
		return nil
	}
	defer syscall.SyscallN(comVTableFn(factory, 2), uintptr(factory)) // IUnknown::Release

	enumAdapters1 := comVTableFn(factory, 12)
	var list []dxgiAdapterStatic
	seenLUID := make(map[string]bool)

	for idx := uintptr(0); idx < 16 && len(list) < 8; idx++ {
		var adapter unsafe.Pointer
		r, _, _ := syscall.SyscallN(enumAdapters1, uintptr(factory), idx, uintptr(unsafe.Pointer(&adapter)))
		if r != 0 || adapter == nil {
			break
		}
		var desc dxgiAdapterDesc1
		getDesc1 := comVTableFn(adapter, 10)
		hrDesc, _, _ := syscall.SyscallN(getDesc1, uintptr(adapter), uintptr(unsafe.Pointer(&desc)))
		syscall.SyscallN(comVTableFn(adapter, 2), uintptr(adapter)) // Release adapter

		if hrDesc != 0 {
			continue
		}
		// Skip DXGI_ADAPTER_FLAG_SOFTWARE (2) e.g. Microsoft Basic Render Driver
		if (desc.Flags & 2) != 0 {
			continue
		}
		luid := fmt.Sprintf("luid_0x%08x_0x%08x", uint32(desc.AdapterLuid.HighPart), desc.AdapterLuid.LowPart)
		if seenLUID[luid] {
			continue
		}
		seenLUID[luid] = true

		name := strings.TrimSpace(syscall.UTF16ToString(desc.Description[:]))
		if name == "" {
			name = "GPU"
		}
		vendor := vendorNameFromPCI(desc.VendorId)
		dedMB := float64(desc.DedicatedVideoMemory) / mibBytes
		shaMB := float64(desc.SharedSystemMemory) / mibBytes
		list = append(list, dxgiAdapterStatic{
			Available:   true,
			Name:        name,
			Vendor:      vendor,
			Kind:        classifyGPUKind(vendor, dedMB),
			LUIDPrefix:  luid,
			VRAMTotalMB: dedMB,
			SharedMB:    shaMB,
			NVMLIdx:     -1,
		})
	}
	return list
}

// initADL2 attempts optional read-only initialization of AMD atiadlxx.dll for GPU temperature.
func (g *gpuCollector) initADL2() {
	dll := syscall.NewLazyDLL("atiadlxx.dll")
	if err := dll.Load(); err != nil {
		return
	}
	pCreate := dll.NewProc("ADL2_Main_Control_Create")
	pDestroy := dll.NewProc("ADL2_Main_Control_Destroy")
	pNum := dll.NewProc("ADL2_Adapter_NumberOfAdapters_Get")
	pActive := dll.NewProc("ADL2_Adapter_Active_Get")
	pODNTemp := dll.NewProc("ADL2_OverdriveN_Temperature_Get")
	if pCreate.Find() != nil || pDestroy.Find() != nil || pODNTemp.Find() != nil {
		return
	}
	// ADL_MAIN_MALLOC_CALLBACK takes a 32-bit int (ECX on x64): MUST mask upper 32 bits!
	pLocalAlloc := modKernel32.NewProc("LocalAlloc")
	allocCb := syscall.NewCallback(func(rawSize uintptr) uintptr {
		sz := int32(rawSize)
		if sz <= 0 || sz > 64*1024*1024 {
			return 0
		}
		ptr, _, _ := pLocalAlloc.Call(0x0040, uintptr(sz)) // LPTR
		return ptr
	})
	var ctx uintptr
	r, _, _ := pCreate.Call(allocCb, 1, uintptr(unsafe.Pointer(&ctx)))
	if r != 0 || ctx == 0 {
		return
	}
	chosen := int32(0)
	if pNum.Find() == nil && pActive.Find() == nil {
		var n int32
		if r2, _, _ := pNum.Call(ctx, uintptr(unsafe.Pointer(&n))); r2 == 0 && n > 0 {
			if n > 64 {
				n = 64
			}
			for i := int32(0); i < n; i++ {
				var active int32
				if r3, _, _ := pActive.Call(ctx, uintptr(i), uintptr(unsafe.Pointer(&active))); r3 == 0 && active != 0 {
					chosen = i
					break
				}
			}
		}
	}
	g.adlReady = true
	g.adlCtx = ctx
	g.adlAdapter = chosen
	g.pAdlDestroy = pDestroy
	g.pAdlODNTemp = pODNTemp
}

func (g *gpuCollector) pollNVMLDevice(dev uintptr, out *GPUDevice) bool {
	gotAny := false
	if g.pNvmlGetUtil.Find() == nil {
		var u nvmlUtil
		if r, _, _ := g.pNvmlGetUtil.Call(dev, uintptr(unsafe.Pointer(&u))); r == 0 {
			out.UsagePct = round1Ptr(float64(u.Gpu))
			gotAny = true
		}
	}
	if g.pNvmlGetMem.Find() == nil {
		var m nvmlMem
		if r, _, _ := g.pNvmlGetMem.Call(dev, uintptr(unsafe.Pointer(&m))); r == 0 && m.Total > 0 {
			out.VRAMUsedMB = round1Ptr(float64(m.Used) / mibBytes)
			out.VRAMTotalMB = round1Ptr(float64(m.Total) / mibBytes)
			gotAny = true
		}
	}
	if g.pNvmlGetTemp.Find() == nil {
		var temp uint32
		if r, _, _ := g.pNvmlGetTemp.Call(dev, 0, uintptr(unsafe.Pointer(&temp))); r == 0 {
			out.TempC = round1Ptr(float64(temp))
		}
	}
	if g.pNvmlGetPower.Find() == nil {
		var mw uint32
		if r, _, _ := g.pNvmlGetPower.Call(dev, uintptr(unsafe.Pointer(&mw))); r == 0 && mw > 0 {
			out.PowerW = round1Ptr(float64(mw) / 1000.0)
		}
	}
	if g.pNvmlGetFan.Find() == nil {
		var fan uint32
		if r, _, _ := g.pNvmlGetFan.Call(dev, uintptr(unsafe.Pointer(&fan))); r == 0 && fan <= 100 {
			out.FanPct = round1Ptr(float64(fan))
		}
	}
	return gotAny
}

func computePDHVRAM(ad dxgiAdapterStatic, dedUsed, shaUsed *float64, out *GPUDevice) {
	isIGPU := ad.Kind == "integrated" || ad.VRAMTotalMB < 512.0
	if isIGPU && (ad.SharedMB > 0 || shaUsed != nil) {
		out.SharedVRAM = true
		if tot := ad.VRAMTotalMB + ad.SharedMB; tot > 0 {
			out.VRAMTotalMB = round1Ptr(tot)
		}
		if dedUsed != nil || shaUsed != nil {
			sum := 0.0
			if dedUsed != nil {
				sum += *dedUsed
			}
			if shaUsed != nil {
				sum += *shaUsed
			}
			out.VRAMUsedMB = round1Ptr(sum)
		}
	} else {
		out.SharedVRAM = false
		if ad.VRAMTotalMB > 0 {
			out.VRAMTotalMB = round1Ptr(ad.VRAMTotalMB)
		}
		out.VRAMUsedMB = dedUsed
	}
}

func selectPrimaryGPU(gpus []GPUDevice) GPUInfo {
	if len(gpus) == 0 {
		return GPUInfo{
			Available: false,
			Name:      "N/A",
			Vendor:    "unknown",
			Source:    "none",
		}
	}
	// Prefer discrete GPU if active > 5%, else highest usage_pct, else gpus[0].
	pick := -1
	bestDisc := 5.0
	for i, d := range gpus {
		if d.Kind == "discrete" && d.UsagePct != nil && *d.UsagePct > bestDisc {
			bestDisc = *d.UsagePct
			pick = i
		}
	}
	if pick < 0 {
		bestAny := 0.0
		for i, d := range gpus {
			if d.UsagePct != nil && *d.UsagePct > bestAny {
				bestAny = *d.UsagePct
				pick = i
			}
		}
	}
	if pick < 0 {
		pick = 0
	}
	d := gpus[pick]
	return GPUInfo{
		Available:   true,
		Name:        d.Name,
		Vendor:      d.Vendor,
		Source:      d.Source,
		UsagePct:    d.UsagePct,
		TempC:       d.TempC,
		VRAMUsedMB:  d.VRAMUsedMB,
		VRAMTotalMB: d.VRAMTotalMB,
		PowerW:      d.PowerW,
		FanPct:      d.FanPct,
	}
}

func (g *gpuCollector) PollAll(pdh *pdhCollector, lhmGPUTemp *float64) ([]GPUDevice, GPUInfo) {
	gpus := make([]GPUDevice, 0, len(g.dxgiList))

	if len(g.dxgiList) > 0 {
		usedLHM := false
		usedADL := false
		for i, ad := range g.dxgiList {
			dev := GPUDevice{
				Index:  i,
				Name:   ad.Name,
				Vendor: ad.Vendor,
				Kind:   ad.Kind,
			}

			if ad.NVMLIdx >= 0 && ad.NVMLIdx < len(g.nvmlDevs) && g.nvmlReady {
				dev.Source = "nvml"
				dev.SharedVRAM = false
				if g.pollNVMLDevice(g.nvmlDevs[ad.NVMLIdx].Handle, &dev) {
					if dev.VRAMTotalMB == nil && ad.VRAMTotalMB > 0 {
						dev.VRAMTotalMB = round1Ptr(ad.VRAMTotalMB)
					}
					gpus = append(gpus, dev)
					continue
				}
				// Optimus sleeping dGPU in D3cold: lazily open PDH GPU and keep adapter in gpus[]
				if pdh != nil {
					pdh.EnsureGPU()
				}
			}

			utilPct, dedUsed, shaUsed := pdh.ReadGPUByLUID(ad.LUIDPrefix)
			if utilPct == nil && pdh != nil && pdh.includeGPU && pdh.collectedCount >= 2 {
				if len(g.dxgiList) == 1 {
					utilPct, _, _ = pdh.ReadGPUByLUID("")
				} else {
					utilPct = round1Ptr(0.0)
				}
			}

			if ad.NVMLIdx >= 0 && utilPct == nil && dedUsed == nil {
				dev.Source = "nvml"
				dev.UsagePct = round1Ptr(0.0)
				dev.SharedVRAM = false
				if ad.VRAMTotalMB > 0 {
					dev.VRAMTotalMB = round1Ptr(ad.VRAMTotalMB)
				}
			} else {
				dev.Source = "dxgi+pdh"
				dev.UsagePct = utilPct
				computePDHVRAM(ad, dedUsed, shaUsed, &dev)
			}

			if dev.TempC == nil && g.adlReady && g.pAdlODNTemp != nil && !usedADL && ad.Vendor == "amd" {
				var milliC int32
				if r, _, _ := g.pAdlODNTemp.Call(g.adlCtx, uintptr(g.adlAdapter), 1, uintptr(unsafe.Pointer(&milliC))); r == 0 && milliC > 0 && milliC < 150000 {
					dev.TempC = round1Ptr(float64(milliC) / 1000.0)
					usedADL = true
				}
			}
			if dev.TempC == nil && lhmGPUTemp != nil && !usedLHM {
				dev.TempC = round1Ptr(*lhmGPUTemp)
				usedLHM = true
			}
			gpus = append(gpus, dev)
		}
	} else if g.nvmlReady && len(g.nvmlDevs) > 0 {
		for i, nd := range g.nvmlDevs {
			dev := GPUDevice{
				Index:      i,
				Name:       nd.Name,
				Vendor:     "nvidia",
				Kind:       "discrete",
				Source:     "nvml",
				SharedVRAM: false,
			}
			g.pollNVMLDevice(nd.Handle, &dev)
			gpus = append(gpus, dev)
		}
	}

	return gpus, selectPrimaryGPU(gpus)
}
