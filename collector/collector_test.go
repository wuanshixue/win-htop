package main

import (
	"encoding/binary"
	"encoding/json"
	"math"
	"testing"
	"unsafe"
)

func TestWindowsStructSizes(t *testing.T) {
	if got := unsafe.Sizeof(mibIfRow2{}); got != 1352 {
		t.Fatalf("mibIfRow2 size = %d, want 1352", got)
	}
	if got := unsafe.Sizeof(sysTimeOfDayInfo{}); got != 48 {
		t.Fatalf("sysTimeOfDayInfo size = %d, want 48", got)
	}
	if got := unsafe.Sizeof(sysProcessInfo{}); got != 256 {
		t.Fatalf("sysProcessInfo size = %d, want 256", got)
	}
	if got := unsafe.Sizeof(pdhFmtCounterValueItemW{}); got != 24 {
		t.Fatalf("pdhFmtCounterValueItemW size = %d, want 24", got)
	}
}

func TestIPScoringDefeatsFlClashAndVEthernet(t *testing.T) {
	candidates := []ipCandidate{
		{
			IfIndex:   30,
			Iface:     "FlClash",
			Desc:      "Meta Tunnel",
			IPv4:      "198.18.0.1",
			Gateway:   "198.18.0.2",
			IfType:    ifTypePropVirtual,
			Metric:    0,
			Hardware:  false,
			Connector: false,
		},
		{
			IfIndex:   17,
			Iface:     "vEthernet (Default Switch)",
			Desc:      "Hyper-V Virtual Ethernet Adapter",
			IPv4:      "172.20.16.1",
			Gateway:   "",
			IfType:    6,
			Metric:    5000,
			Hardware:  false,
			Connector: false,
		},
		{
			IfIndex:   10,
			Iface:     "以太网",
			Desc:      "Realtek PCIe GbE Family Controller",
			IPv4:      "192.168.112.159",
			Gateway:   "192.168.112.1",
			IfType:    6,
			Metric:    25,
			Hardware:  true,
			Connector: true,
		},
	}

	info, idx := selectPrimaryIP(candidates)
	if info.IPv4 != "192.168.112.159" || info.Iface != "以太网" || info.Gateway != "192.168.112.1" || idx != 10 {
		t.Fatalf("selectPrimaryIP got (%+v, idx=%d), want 192.168.112.159 (idx=10)", info, idx)
	}
}

func TestWLANIfType71WithoutConnectorPresent(t *testing.T) {
	// Laptop Wi-Fi often has Hardware=true, Connector=false (no physical cable jack).
	cands := []ipCandidate{
		{IfIndex: 30, Iface: "FlClash", Desc: "Meta Tunnel", IPv4: "198.18.0.1", Gateway: "198.18.0.2", IfType: ifTypePropVirtual, Metric: 0},
		{IfIndex: 14, Iface: "本地连接* 10", Desc: "Microsoft Wi-Fi Direct Virtual Adapter", IPv4: "192.168.137.1", IfType: ifTypeIEEE80211, PhysMed: physMedNative80211, Metric: 25},
		{IfIndex: 12, Iface: "WLAN", Desc: "Intel(R) Wi-Fi 6E AX211 160MHz", IPv4: "192.168.1.88", Gateway: "192.168.1.1", IfType: ifTypeIEEE80211, PhysMed: physMedNative80211, Hardware: true, Connector: false, Metric: 35},
	}
	info, idx := selectPrimaryIP(cands)
	if info.IPv4 != "192.168.1.88" || info.Iface != "WLAN" || idx != 12 {
		t.Fatalf("WLAN IP selection got (%+v, idx=%d), want 192.168.1.88 WLAN idx=12", info, idx)
	}

	// Active WLAN delta must beat idle Ethernet dock with larger historical InOctets
	rows := []netIfSample{
		{IfIndex: 8, Alias: "以太网", Desc: "Realtek USB GbE", Type: ifTypeEthernet, PhysMed: physMed802_3, Hardware: true, Connector: true, OperUp: true, LinkMbps: 1000, InOctets: 500_000_000, OutOctets: 100_000_000},
		{IfIndex: 12, Alias: "WLAN", Desc: "Intel(R) Wi-Fi 6E AX211", Type: ifTypeIEEE80211, PhysMed: physMedNative80211, Hardware: true, Connector: false, OperUp: true, LinkMbps: 1201, InOctets: 2_000_000, OutOctets: 500_000},
		{IfIndex: 30, Alias: "FlClash", Desc: "Meta Tunnel", Type: ifTypePropVirtual, OperUp: true, InOctets: 999_999_999, OutOctets: 999_999_999},
		{IfIndex: 15, Alias: "蓝牙网络连接", Desc: "Bluetooth Device (Personal Area Network)", Type: ifTypeEthernet, Hardware: true, Connector: true, OperUp: true, InOctets: 100},
	}
	prevMap := map[uint32]netIfSample{
		8:  {IfIndex: 8, InOctets: 500_000_000, OutOctets: 100_000_000},
		12: {IfIndex: 12, InOctets: 1_500_000, OutOctets: 400_000},
	}
	chosen, rx, tx, ok := selectActiveNetInterface(rows, prevMap, 8, 1.0)
	if !ok || chosen.IfIndex != 12 || chosen.Alias != "WLAN" || math.Abs(rx-500_000) > 1 || math.Abs(tx-100_000) > 1 {
		t.Fatalf("selectActiveNetInterface got (%+v, rx=%.1f, tx=%.1f, ok=%v), want WLAN idx=12 rx=500000 tx=100000", chosen, rx, tx, ok)
	}
}

func TestIPScoringVirtualMachineAndEmptyFallback(t *testing.T) {
	// VM with only synthetic NIC (no HardwareInterface) vs Clash TUN
	vmCandidates := []ipCandidate{
		{IfIndex: 5, Iface: "Clash", Desc: "Wintun Userspace Tunnel", IPv4: "198.18.0.1", Gateway: "198.18.0.2", IfType: 53, Metric: 0},
		{IfIndex: 2, Iface: "Ethernet0", Desc: "Red Hat VirtIO Ethernet Adapter", IPv4: "10.0.2.15", Gateway: "10.0.2.2", IfType: 6, Metric: 25},
	}
	info, idx := selectPrimaryIP(vmCandidates)
	if info.IPv4 != "10.0.2.15" || idx != 2 {
		t.Fatalf("VM fallback got (%+v, idx=%d), want 10.0.2.15 (idx=2)", info, idx)
	}

	empty, idx0 := selectPrimaryIP(nil)
	if empty.IPv4 != "N/A" || idx0 != 0 {
		t.Fatalf("empty IP fallback got (%+v, idx=%d)", empty, idx0)
	}
}

func TestACPIStubDetector(t *testing.T) {
	f := newACPIStubFilter()

	// 1. Static ASUS 3010 (27.85°C) must be flagged as acpi-stub with TempC == nil
	for tick := 0; tick < 5; tick++ {
		res, ok := f.Evaluate([]pdhThermalReading{
			{ZoneName: `\_TZ.TZ00`, TempC: 27.85, RawValue: 3010, HighPrec: true},
		})
		if !ok {
			t.Fatalf("tick %d: expected ok=true", tick)
		}
		if res.TempC != nil || res.Source != "acpi-stub" {
			t.Fatalf("tick %d: got TempC=%v Source=%q, want nil / acpi-stub", tick, res.TempC, res.Source)
		}
	}

	// 2. If the same zone later moves by >= 0.2°C (real laptop EC sensor), promote to acpi-pdh!
	res, ok := f.Evaluate([]pdhThermalReading{
		{ZoneName: `\_TZ.TZ00`, TempC: 31.45, RawValue: 3046, HighPrec: true},
	})
	if !ok || res.TempC == nil || res.Source != "acpi-pdh" || math.Abs(*res.TempC-31.5) > 0.05 {
		t.Fatalf("expected promotion to live 31.5C acpi-pdh, got %+v (ok=%v)", res, ok)
	}

	// 3. Multiple zones: one static 3000 (26.85°C), one live 52.3°C -> pick live zone!
	f2 := newACPIStubFilter()
	res2, ok2 := f2.Evaluate([]pdhThermalReading{
		{ZoneName: `\_TZ.TZ00`, TempC: 26.85, RawValue: 3000, HighPrec: true},
		{ZoneName: `\_TZ.THRM`, TempC: 52.3, RawValue: 3255, HighPrec: true},
	})
	if !ok2 || res2.TempC == nil || res2.Source != "acpi-pdh" || math.Abs(*res2.TempC-52.3) > 0.05 {
		t.Fatalf("multi-zone expected 52.3C acpi-pdh, got %+v", res2)
	}

	// 4. Out-of-range readings (e.g. 0°C / 200°C) rejected
	f3 := newACPIStubFilter()
	if _, ok3 := f3.Evaluate([]pdhThermalReading{{ZoneName: `\_TZ.BAD`, TempC: 0.0, RawValue: 2732}}); ok3 {
		t.Fatalf("expected 0.0C out-of-range reading to be ignored")
	}
}

func TestCPUDeltaMath(t *testing.T) {
	// Windows semantics: KernelTime INCLUDES IdleTime!
	// Core 0: 100% idle (dIdle=1000, dKernel=1000, dUser=0) -> 0%
	// Core 1: 50% busy  (dIdle=500,  dKernel=700,  dUser=300) -> 50%
	// Core 2: 100% busy (dIdle=0,    dKernel=200,  dUser=800) -> 100%
	// Core 3: zero delta -> 0%
	prev := []sysProcPerfInfo{
		{IdleTime: 1000, KernelTime: 2000, UserTime: 500},
		{IdleTime: 1000, KernelTime: 2000, UserTime: 500},
		{IdleTime: 1000, KernelTime: 2000, UserTime: 500},
		{IdleTime: 1000, KernelTime: 2000, UserTime: 500},
	}
	cur := []sysProcPerfInfo{
		{IdleTime: 2000, KernelTime: 3000, UserTime: 500},
		{IdleTime: 1500, KernelTime: 2700, UserTime: 800},
		{IdleTime: 1000, KernelTime: 2200, UserTime: 1300},
		{IdleTime: 1000, KernelTime: 2000, UserTime: 500},
	}

	overall, cores := calcCPUUsage(prev, cur)
	if len(cores) != 4 {
		t.Fatalf("cores len = %d, want 4", len(cores))
	}
	wantCores := []float64{0, 50, 100, 0}
	for i, w := range wantCores {
		if math.Abs(cores[i]-w) > 0.01 {
			t.Errorf("core[%d] = %.2f, want %.2f", i, cores[i], w)
		}
	}
	// Total across active 3 cores: dTotal=3000, dIdle=1500 -> overall = 50%
	if math.Abs(overall-50.0) > 0.01 {
		t.Errorf("overall = %.2f, want 50.0", overall)
	}
}

func TestNetDeltaMathAndInterfaceSelection(t *testing.T) {
	prev := netIfSample{IfIndex: 10, Alias: "以太网", InOctets: 1000, OutOctets: 500}
	cur := netIfSample{IfIndex: 10, Alias: "以太网", InOctets: 2500, OutOctets: 1000}

	rx, tx := calcNetRates(prev, true, cur, 0.5)
	if math.Abs(rx-3000) > 0.01 || math.Abs(tx-1000) > 0.01 {
		t.Fatalf("calcNetRates got rx=%.1f tx=%.1f, want 3000 / 1000", rx, tx)
	}

	// Counter reset (cur < prev) must clamp to 0 (no huge uint64 wrap!)
	resetCur := netIfSample{IfIndex: 10, Alias: "以太网", InOctets: 100, OutOctets: 50}
	rx2, tx2 := calcNetRates(cur, true, resetCur, 1.0)
	if rx2 != 0 || tx2 != 0 {
		t.Fatalf("counter reset should clamp to 0, got rx=%.1f tx=%.1f", rx2, tx2)
	}

	// Interface switch must return 0 for that transition tick
	otherCur := netIfSample{IfIndex: 12, Alias: "WLAN", InOctets: 999999, OutOctets: 999999}
	rx3, tx3 := calcNetRates(cur, true, otherCur, 1.0)
	if rx3 != 0 || tx3 != 0 {
		t.Fatalf("interface switch should return 0, got rx=%.1f tx=%.1f", rx3, tx3)
	}

	// Filter out WFP filters, FlClash TUN, and vEthernet
	rows := []netIfSample{
		{IfIndex: 21, Alias: "以太网-WFP", OperUp: true, Filter: true, Hardware: false, Connector: false, Type: 6, InOctets: 9999},
		{IfIndex: 30, Alias: "FlClash", OperUp: true, Filter: false, Hardware: false, Connector: false, Type: 53, InOctets: 8888},
		{IfIndex: 17, Alias: "vEthernet", OperUp: true, Filter: false, Hardware: false, Connector: false, Type: 6, InOctets: 7777},
		{IfIndex: 10, Alias: "以太网", OperUp: true, Filter: false, Hardware: true, Connector: true, Type: 6, LinkMbps: 1000, InOctets: 5000},
	}
	picked, ok := selectPrimaryNetInterface(rows, 10)
	if !ok || picked.IfIndex != 10 {
		t.Fatalf("selectPrimaryNetInterface got (%+v, ok=%v), want idx=10", picked, ok)
	}
}

func TestSharedMemoryAndLHMParsers(t *testing.T) {
	// 1. Synthetic HWiNFO v2 buffer
	buf := make([]byte, 64+292*2)
	binary.LittleEndian.PutUint32(buf[0:4], 0x53695748) // "HWiS"
	binary.LittleEndian.PutUint32(buf[32:36], 64)       // readOff
	binary.LittleEndian.PutUint32(buf[36:40], 292)      // readSize
	binary.LittleEndian.PutUint32(buf[40:44], 2)        // readNum
	// Record 0: GPU Temperature (should NOT be chosen as CPU temp)
	binary.LittleEndian.PutUint32(buf[64:68], 1)
	copy(buf[64+12:], "GPU Temperature\x00")
	binary.LittleEndian.PutUint64(buf[64+284:64+292], math.Float64bits(42.0))
	// Record 1: CPU Package
	off1 := 64 + 292
	binary.LittleEndian.PutUint32(buf[off1:off1+4], 1)
	copy(buf[off1+12:], "CPU Package\x00")
	binary.LittleEndian.PutUint64(buf[off1+284:off1+292], math.Float64bits(61.5))

	if temp, ok := parseHWiNFOBuffer(buf); !ok || math.Abs(temp-61.5) > 0.01 {
		t.Fatalf("parseHWiNFOBuffer got (%.2f, %v), want (61.5, true)", temp, ok)
	}

	// 2. Synthetic CoreTemp buffer (2 cores, Celsius)
	ct := make([]byte, 2700)
	binary.LittleEndian.PutUint32(ct[1536:1540], 2)
	binary.LittleEndian.PutUint32(ct[1544:1548], math.Float32bits(54.0))
	binary.LittleEndian.PutUint32(ct[1548:1552], math.Float32bits(58.5))
	if temp, ok := parseCoreTempBuffer(ct); !ok || math.Abs(temp-58.5) > 0.01 {
		t.Fatalf("parseCoreTempBuffer got (%.2f, %v), want (58.5, true)", temp, ok)
	}

	// 3. Synthetic AIDA64 XML buffer
	aida := []byte("<sys><temp><id>TCPU</id><label>CPU</label><value>49.5</value></temp><temp><id>TCPUPKG</id><label>CPU Package</label><value>55.2</value></temp></sys>\x00")
	if temp, ok := parseAIDA64Buffer(aida); !ok || math.Abs(temp-55.2) > 0.01 {
		t.Fatalf("parseAIDA64Buffer got (%.2f, %v), want (55.2, true)", temp, ok)
	}

	// 4. Synthetic LibreHardwareMonitor JSON tree
	lhm := []byte(`{
		"Text":"Computer",
		"Children":[
			{"Text":"Intel Core i5-14490F","Children":[
				{"Text":"Temperatures","Children":[
					{"Text":"Core #0","Value":"51.0 °C"},
					{"Text":"CPU Package","Value":"56.8 °C"}
				]}
			]},
			{"Text":"NVIDIA GeForce RTX 3050","Children":[
				{"Text":"Temperatures","Children":[
					{"Text":"GPU Core","Value":"34.0 °C"}
				]}
			]}
		]
	}`)
	cpuT, gpuT := parseLHMJSON(lhm)
	if cpuT == nil || math.Abs(*cpuT-56.8) > 0.05 {
		t.Fatalf("parseLHMJSON cpuTemp = %v, want 56.8", cpuT)
	}
	if gpuT == nil || math.Abs(*gpuT-34.0) > 0.05 {
		t.Fatalf("parseLHMJSON gpuTemp = %v, want 34.0", gpuT)
	}

	// 5. Synthetic MSI Afterburner buffer: must ignore CPU usage (%) and CPU power (W), accept °C and °F
	makeMAHM := func(entries []struct {
		name, units string
		val         float32
	}) []byte {
		const hdrSize = 32
		const entrySize = 1324
		b := make([]byte, hdrSize+len(entries)*entrySize)
		binary.LittleEndian.PutUint32(b[0:4], 0x4D41484D)
		binary.LittleEndian.PutUint32(b[8:12], hdrSize)
		binary.LittleEndian.PutUint32(b[12:16], uint32(len(entries)))
		binary.LittleEndian.PutUint32(b[16:20], entrySize)
		for i, e := range entries {
			off := hdrSize + i*entrySize
			copy(b[off:off+260], e.name+"\x00")
			copy(b[off+260:off+520], e.units+"\x00")
			binary.LittleEndian.PutUint32(b[off+1300:off+1304], math.Float32bits(e.val))
		}
		return b
	}
	mahmNoTemp := makeMAHM([]struct {
		name, units string
		val         float32
	}{
		{"CPU usage", "%", 45.0},
		{"CPU power", "W", 55.0},
		{"CPU clock", "MHz", 3600.0},
	})
	if temp, ok := parseAfterburnerBuffer(mahmNoTemp); ok {
		t.Fatalf("parseAfterburnerBuffer should reject non-temp CPU sensors, got %.2f", temp)
	}
	mahmWin1252C := makeMAHM([]struct {
		name, units string
		val         float32
	}{
		{"CPU usage", "%", 45.0},
		{"CPU temperature", "\xb0C", 62.5},
	})
	if temp, ok := parseAfterburnerBuffer(mahmWin1252C); !ok || math.Abs(temp-62.5) > 0.01 {
		t.Fatalf("parseAfterburnerBuffer win1252 °C got (%.2f, %v), want (62.5, true)", temp, ok)
	}
	mahmFahr := makeMAHM([]struct {
		name, units string
		val         float32
	}{
		{"CPU temperature", "°F", 140.0},
	})
	if temp, ok := parseAfterburnerBuffer(mahmFahr); !ok || math.Abs(temp-60.0) > 0.01 {
		t.Fatalf("parseAfterburnerBuffer °F got (%.2f, %v), want (60.0, true)", temp, ok)
	}
}

func TestUTF16PtrToStringNearAllocationTail(t *testing.T) {
	// Small 4-element Go allocation: previous unsafe.Slice(p, 512) crashed under -d=checkptr
	s := []uint16{'L', 'A', 'N', 0}
	if got := utf16PtrToString(&s[0]); got != "LAN" {
		t.Fatalf("utf16PtrToString = %q, want %q", got, "LAN")
	}
}

func TestReadMemorySwapFallbackBounds(t *testing.T) {
	m := readMemory(0, false)
	if m.TotalMB <= 0 {
		t.Fatalf("TotalMB = %.1f, want > 0", m.TotalMB)
	}
	if m.SwapUsedMB < 0 || m.SwapUsedMB > m.SwapTotalMB+0.01 {
		t.Fatalf("SwapUsedMB = %.1f out of bounds [0, %.1f]", m.SwapUsedMB, m.SwapTotalMB)
	}
}

func TestPawnIODecoders(t *testing.T) {
	// Real i5-14490F sample: 0x88460800 -> valid=1, delta=70, TjMax=100 => 30.0°C
	if got, ok := decodeIntelDTS(0x88460800, 100); !ok || math.Abs(got-30.0) > 0.01 {
		t.Fatalf("decodeIntelDTS(0x88460800, 100) = (%.2f, %v), want (30.0, true)", got, ok)
	}
	// Bit 31 cleared (invalid reading) -> must reject
	if got, ok := decodeIntelDTS(0x08460800, 100); ok {
		t.Fatalf("decodeIntelDTS invalid bit31 should fail, got %.2f", got)
	}
	// AMD SMN THM_TCON_CUR_TMP: 52.5°C = 420 * 0.125 -> (420 << 21)
	if got, ok := decodeAMDTcon(uint32(420)<<21); !ok || math.Abs(got-52.5) > 0.01 {
		t.Fatalf("decodeAMDTcon normal = (%.2f, %v), want (52.5, true)", got, ok)
	}
	// AMD SMN with bit 19 range select (-49°C offset): (792 * 0.125) - 49 = 50.0°C
	if got, ok := decodeAMDTcon((uint32(792)<<21)|(1<<19)); !ok || math.Abs(got-50.0) > 0.01 {
		t.Fatalf("decodeAMDTcon range-sel = (%.2f, %v), want (50.0, true)", got, ok)
	}
}

func TestMultiGPUOptimusLogicAndSchema(t *testing.T) {
	// 1. Kind classification
	if got := classifyGPUKind("intel", 128); got != "integrated" {
		t.Fatalf("intel 128MB kind = %q, want integrated", got)
	}
	if got := classifyGPUKind("intel", 16384); got != "discrete" {
		t.Fatalf("intel 16GB kind = %q, want discrete", got)
	}
	if got := classifyGPUKind("amd", 1024); got != "integrated" {
		t.Fatalf("amd 1024MB kind = %q, want integrated", got)
	}
	if got := classifyGPUKind("nvidia", 8188); got != "discrete" {
		t.Fatalf("nvidia 8GB kind = %q, want discrete", got)
	}

	// 2. Optimus DXGI + NVML binding & PDH-needed check
	gc := &gpuCollector{
		nvmlReady: true,
		dxgiList: []dxgiAdapterStatic{
			{Available: true, Name: "Intel(R) Iris(R) Xe Graphics", Vendor: "intel", Kind: "integrated", LUIDPrefix: "luid_0x00000000_0x00001111", VRAMTotalMB: 128, SharedMB: 8064, NVMLIdx: -1},
			{Available: true, Name: "NVIDIA GeForce RTX 4060 Laptop GPU", Vendor: "nvidia", Kind: "discrete", LUIDPrefix: "luid_0x00000000_0x00002222", VRAMTotalMB: 8188, SharedMB: 8064, NVMLIdx: -1},
		},
		nvmlDevs: []nvmlDeviceEntry{
			{Handle: 1, Name: "NVIDIA GeForce RTX 4060 Laptop GPU"},
		},
	}
	bindDXGINVML(gc.dxgiList, gc.nvmlDevs)
	if gc.dxgiList[0].NVMLIdx != -1 || gc.dxgiList[1].NVMLIdx != 0 {
		t.Fatalf("bindDXGINVML got [%d, %d], want [-1, 0]", gc.dxgiList[0].NVMLIdx, gc.dxgiList[1].NVMLIdx)
	}
	if !gc.NeedsPDHGPU() {
		t.Fatalf("Optimus dual-GPU must keep NeedsPDHGPU() == true even when NVML is ready")
	}

	// 3. Shared VRAM vs Dedicated VRAM
	g0 := GPUDevice{Index: 0, Name: gc.dxgiList[0].Name, Vendor: "intel", Kind: "integrated", Source: "dxgi+pdh", UsagePct: round1Ptr(18.2)}
	computePDHVRAM(gc.dxgiList[0], round1Ptr(90.0), round1Ptr(1150.5), &g0)
	if !g0.SharedVRAM || g0.VRAMUsedMB == nil || math.Abs(*g0.VRAMUsedMB-1240.5) > 0.05 || g0.VRAMTotalMB == nil || math.Abs(*g0.VRAMTotalMB-8192.0) > 0.05 {
		t.Fatalf("iGPU shared VRAM mismatch: %+v", g0)
	}
	g1 := GPUDevice{Index: 1, Name: gc.dxgiList[1].Name, Vendor: "nvidia", Kind: "discrete", Source: "nvml", UsagePct: round1Ptr(0.0), TempC: round1Ptr(38.0), PowerW: round1Ptr(5.2), FanPct: round1Ptr(0.0)}
	computePDHVRAM(gc.dxgiList[1], round1Ptr(210.0), round1Ptr(40.0), &g1)
	if g1.SharedVRAM || g1.VRAMUsedMB == nil || math.Abs(*g1.VRAMUsedMB-210.0) > 0.05 || g1.VRAMTotalMB == nil || math.Abs(*g1.VRAMTotalMB-8188.0) > 0.05 {
		t.Fatalf("dGPU dedicated VRAM mismatch: %+v", g1)
	}

	// 4. Primary GPU selection
	pIdle := selectPrimaryGPU([]GPUDevice{g0, g1})
	if !pIdle.Available || pIdle.Vendor != "intel" || *pIdle.UsagePct != 18.2 {
		t.Fatalf("sleeping dGPU should fall back to active iGPU, got %+v", pIdle)
	}
	g1Active := g1
	g1Active.UsagePct = round1Ptr(42.0)
	pGaming := selectPrimaryGPU([]GPUDevice{g0, g1Active})
	if !pGaming.Available || pGaming.Vendor != "nvidia" || *pGaming.UsagePct != 42.0 {
		t.Fatalf("active discrete >5%% should win primary GPU, got %+v", pGaming)
	}
	pEmpty := selectPrimaryGPU(nil)
	if pEmpty.Available || pEmpty.Source != "none" {
		t.Fatalf("empty gpus should yield available=false, got %+v", pEmpty)
	}
}

func TestLockedJSONSchemaCompletenessAndSanitization(t *testing.T) {
	// Deliberately inject NaN/Inf and nil slices to prove sanitizeSnapshot protects scriptc JSON.parse!
	nan := math.NaN()
	inf := math.Inf(1)
	snap := Snapshot{
		V:         1,
		TsMs:      1797492376123,
		LocalTime: "2026-12-17 15:26:16",
		TzLabel:   "UTC+08:00",
		Hostname:  "TEST-HOST",
		BootTime:  "2026-12-17 08:58:34",
		UptimeSec: inf,
		IP:        IPInfo{IPv4: "192.168.1.10", Iface: "以太网", Gateway: "192.168.1.1"},
		CPU: CPUInfo{
			Model:         "Test CPU",
			PhysicalCores: 8, PCores: 8, ECores: 0, LogicalCores: 16,
			UsagePct:   nan,
			FreqMHz:    3600,
			CoresPct:   nil, // must serialize as [] not null
			TempC:      &nan, // must sanitize to null
			TempSource: "acpi-stub",
			TempNote:   acpiStubNote,
		},
		GPU: GPUInfo{
			Available:   true,
			Name:        "Test GPU",
			Vendor:      "nvidia",
			Source:      "nvml",
			UsagePct:    round1Ptr(25.4),
			TempC:       nil,
			VRAMUsedMB:  round1Ptr(1024.0),
			VRAMTotalMB: round1Ptr(6144.0),
			PowerW:      &inf, // must sanitize to null
			FanPct:      round1Ptr(40.0),
		},
		Mem: MemInfo{
			UsedMB: 8192, AvailMB: 8192, TotalMB: 16384, Pct: 50,
			CommitUsedMB: 10000, CommitLimitMB: 20000, SwapUsedMB: 1000, SwapTotalMB: 4000, CacheMB: 2048,
			ProcCount: 200, ThreadCount: 3000, HandleCount: 90000,
		},
		Net:       NetInfo{Iface: "以太网", LinkMbps: 1000, RxBps: nan, TxBps: 500, RxTotalBytes: 100, TxTotalBytes: 200},
		Procs:     nil, // must serialize as [] not null
		CollectMs: 2.5,
	}

	sanitizeSnapshot(&snap)

	raw, err := json.Marshal(snap)
	if err != nil {
		t.Fatalf("json.Marshal failed: %v", err)
	}

	var m map[string]any
	if err := json.Unmarshal(raw, &m); err != nil {
		t.Fatalf("json.Unmarshal failed: %v", err)
	}

	requireKeys := func(obj map[string]any, section string, keys []string, nullable map[string]bool) {
		for _, k := range keys {
			val, exists := obj[k]
			if !exists {
				t.Errorf("section %s missing required key %q", section, k)
				continue
			}
			if val == nil && !nullable[k] {
				t.Errorf("section %s key %q must NOT be null", section, k)
			}
		}
	}

	requireKeys(m, "root", []string{"v", "ts_ms", "local_time", "tz_label", "hostname", "boot_time", "uptime_sec", "ip", "cpu", "gpu", "gpus", "mem", "net", "procs", "collect_ms"}, nil)
	requireKeys(m["ip"].(map[string]any), "ip", []string{"ipv4", "iface", "gateway"}, nil)
	requireKeys(m["cpu"].(map[string]any), "cpu", []string{"model", "physical_cores", "p_cores", "e_cores", "logical_cores", "usage_pct", "freq_mhz", "cores_pct", "temp_c", "temp_source", "temp_note"}, map[string]bool{"temp_c": true})
	requireKeys(m["gpu"].(map[string]any), "gpu", []string{"available", "name", "vendor", "source", "usage_pct", "temp_c", "vram_used_mb", "vram_total_mb", "power_w", "fan_pct"}, map[string]bool{"usage_pct": true, "temp_c": true, "vram_used_mb": true, "vram_total_mb": true, "power_w": true, "fan_pct": true})
	requireKeys(m["mem"].(map[string]any), "mem", []string{"used_mb", "avail_mb", "total_mb", "pct", "commit_used_mb", "commit_limit_mb", "swap_used_mb", "swap_total_mb", "cache_mb", "proc_count", "thread_count", "handle_count"}, nil)
	requireKeys(m["net"].(map[string]any), "net", []string{"iface", "link_mbps", "rx_bps", "tx_bps", "rx_total_bytes", "tx_total_bytes"}, nil)

	// Verify cores_pct, gpus, and procs are JSON arrays ([]), not null
	if _, ok := m["cpu"].(map[string]any)["cores_pct"].([]any); !ok {
		t.Fatalf("cpu.cores_pct is not a JSON array")
	}
	if _, ok := m["gpus"].([]any); !ok {
		t.Fatalf("gpus is not a JSON array")
	}
	if _, ok := m["procs"].([]any); !ok {
		t.Fatalf("procs is not a JSON array")
	}
}
