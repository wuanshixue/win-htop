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
	LUIDPrefix  string
	VRAMTotalMB float64
	SharedMB    float64
}

type gpuCollector struct {
	// Tier 1: NVML
	nvmlReady bool
	nvmlDLL   *syscall.LazyDLL
	nvmlDev   uintptr
	nvmlName  string

	pNvmlShutdown *syscall.LazyProc
	pNvmlGetUtil  *syscall.LazyProc
	pNvmlGetMem   *syscall.LazyProc
	pNvmlGetTemp  *syscall.LazyProc
	pNvmlGetPower *syscall.LazyProc
	pNvmlGetFan   *syscall.LazyProc

	// Tier 2: DXGI + PDH (+ optional AMD ADL2)
	dxgiList    []dxgiAdapterStatic
	dxgiPrimary int

	// Optional AMD ADL2 temp
	adlReady    bool
	adlCtx      uintptr
	adlAdapter  int32
	pAdlDestroy *syscall.LazyProc
	pAdlODNTemp *syscall.LazyProc
}

func newGPUCollector() *gpuCollector {
	g := &gpuCollector{dxgiPrimary: -1}
	g.dxgiList, g.dxgiPrimary = probeDXGIAdapters()
	if g.initNVML() {
		return g
	}
	for _, ad := range g.dxgiList {
		if ad.Vendor == "amd" {
			g.initADL2()
			break
		}
	}
	return g
}

func (g *gpuCollector) NeedsPDHGPU() bool {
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
		if count == 0 {
			if pShut.Find() == nil {
				pShut.Call()
			}
			return false
		}
		var dev uintptr
		if r, _, _ := pHnd.Call(0, uintptr(unsafe.Pointer(&dev))); r != 0 || dev == 0 {
			if pShut.Find() == nil {
				pShut.Call()
			}
			return false
		}
		name := "NVIDIA GPU"
		if pName.Find() == nil {
			var nb [96]byte
			if r, _, _ := pName.Call(dev, uintptr(unsafe.Pointer(&nb[0])), uintptr(len(nb))); r == 0 {
				name = cStringBytes(nb[:])
			}
		}
		g.nvmlReady = true
		g.nvmlDLL = dll
		g.nvmlDev = dev
		g.nvmlName = name
		g.pNvmlShutdown = pShut
		g.pNvmlGetUtil = dll.NewProc("nvmlDeviceGetUtilizationRates")
		g.pNvmlGetMem = dll.NewProc("nvmlDeviceGetMemoryInfo")
		g.pNvmlGetTemp = dll.NewProc("nvmlDeviceGetTemperature")
		g.pNvmlGetPower = dll.NewProc("nvmlDeviceGetPowerUsage")
		g.pNvmlGetFan = dll.NewProc("nvmlDeviceGetFanSpeed")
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

func probeDXGIAdapters() ([]dxgiAdapterStatic, int) {
	dll := syscall.NewLazyDLL("dxgi.dll")
	if err := dll.Load(); err != nil {
		return nil, -1
	}
	pCreate := dll.NewProc("CreateDXGIFactory1")
	if pCreate.Find() != nil {
		return nil, -1
	}
	var factory unsafe.Pointer
	hr, _, _ := pCreate.Call(uintptr(unsafe.Pointer(&iidIDXGIFactory1)), uintptr(unsafe.Pointer(&factory)))
	if hr != 0 || factory == nil {
		return nil, -1
	}
	defer syscall.SyscallN(comVTableFn(factory, 2), uintptr(factory)) // IUnknown::Release

	enumAdapters1 := comVTableFn(factory, 12)
	var list []dxgiAdapterStatic
	primaryIdx := -1
	var bestVRAM uintptr

	for idx := uintptr(0); idx < 16; idx++ {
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
		ad := dxgiAdapterStatic{
			Available:   true,
			Name:        strings.TrimSpace(syscall.UTF16ToString(desc.Description[:])),
			Vendor:      vendorNameFromPCI(desc.VendorId),
			LUIDPrefix:  fmt.Sprintf("luid_0x%08X_0x%08X", uint32(desc.AdapterLuid.HighPart), desc.AdapterLuid.LowPart),
			VRAMTotalMB: float64(desc.DedicatedVideoMemory) / mibBytes,
			SharedMB:    float64(desc.SharedSystemMemory) / mibBytes,
		}
		if primaryIdx < 0 || desc.DedicatedVideoMemory > bestVRAM {
			bestVRAM = desc.DedicatedVideoMemory
			primaryIdx = len(list)
		}
		list = append(list, ad)
	}
	return list, primaryIdx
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

func (g *gpuCollector) Poll(pdh *pdhCollector, lhmGPUTemp *float64) GPUInfo {
	if g.nvmlReady {
		out := GPUInfo{
			Available: true,
			Name:      g.nvmlName,
			Vendor:    "nvidia",
			Source:    "nvml",
		}
		if g.pNvmlGetUtil.Find() == nil {
			var u nvmlUtil
			if r, _, _ := g.pNvmlGetUtil.Call(g.nvmlDev, uintptr(unsafe.Pointer(&u))); r == 0 {
				out.UsagePct = round1Ptr(float64(u.Gpu))
			}
		}
		if g.pNvmlGetMem.Find() == nil {
			var m nvmlMem
			if r, _, _ := g.pNvmlGetMem.Call(g.nvmlDev, uintptr(unsafe.Pointer(&m))); r == 0 {
				out.VRAMUsedMB = round1Ptr(float64(m.Used) / mibBytes)
				out.VRAMTotalMB = round1Ptr(float64(m.Total) / mibBytes)
			}
		}
		if g.pNvmlGetTemp.Find() == nil {
			var temp uint32
			// NVML_TEMPERATURE_GPU = 0
			if r, _, _ := g.pNvmlGetTemp.Call(g.nvmlDev, 0, uintptr(unsafe.Pointer(&temp))); r == 0 {
				out.TempC = round1Ptr(float64(temp))
			}
		}
		if g.pNvmlGetPower.Find() == nil {
			var mw uint32
			if r, _, _ := g.pNvmlGetPower.Call(g.nvmlDev, uintptr(unsafe.Pointer(&mw))); r == 0 && mw > 0 {
				out.PowerW = round1Ptr(float64(mw) / 1000.0)
			}
		}
		if g.pNvmlGetFan.Find() == nil {
			var fan uint32
			if r, _, _ := g.pNvmlGetFan.Call(g.nvmlDev, uintptr(unsafe.Pointer(&fan))); r == 0 && fan <= 100 {
				out.FanPct = round1Ptr(float64(fan))
			}
		}
		if out.UsagePct != nil || out.VRAMUsedMB != nil {
			return out
		}
		// Sleeping Optimus dGPU returned nothing -> lazily enable PDH GPU fallback
		if pdh != nil {
			pdh.EnsureGPU()
		}
	}

	if len(g.dxgiList) > 0 && g.dxgiPrimary >= 0 {
		chosen := g.dxgiPrimary
		utilPct, dedUsed, shaUsed := pdh.ReadGPUByLUID(g.dxgiList[chosen].LUIDPrefix)
		if len(g.dxgiList) > 1 && (utilPct == nil || *utilPct < 0.5) {
			bestU := -1.0
			if utilPct != nil {
				bestU = *utilPct
			}
			for i := range g.dxgiList {
				if i == chosen {
					continue
				}
				u2, d2, s2 := pdh.ReadGPUByLUID(g.dxgiList[i].LUIDPrefix)
				if u2 != nil && *u2 > bestU+1.0 {
					bestU = *u2
					chosen = i
					utilPct, dedUsed, shaUsed = u2, d2, s2
				}
			}
		}
		if utilPct == nil {
			utilPct, _, _ = pdh.ReadGPUByLUID("")
		}

		ad := g.dxgiList[chosen]
		var vramUsed, vramTot *float64
		if ad.VRAMTotalMB >= 512.0 {
			vramTot = round1Ptr(ad.VRAMTotalMB)
			vramUsed = dedUsed
		} else if ad.SharedMB > 0 && (shaUsed != nil || ad.VRAMTotalMB < 16.0) {
			vramTot = round1Ptr(ad.VRAMTotalMB + ad.SharedMB)
			if dedUsed != nil || shaUsed != nil {
				sum := 0.0
				if dedUsed != nil {
					sum += *dedUsed
				}
				if shaUsed != nil {
					sum += *shaUsed
				}
				vramUsed = round1Ptr(sum)
			}
		} else if ad.VRAMTotalMB > 0 {
			vramTot = round1Ptr(ad.VRAMTotalMB)
			vramUsed = dedUsed
		}

		var tempC *float64
		if g.adlReady && g.pAdlODNTemp != nil && ad.Vendor == "amd" {
			var milliC int32
			// ADL_OVERDRIVEN_TEMPERATURE_EDGE = 1
			if r, _, _ := g.pAdlODNTemp.Call(g.adlCtx, uintptr(g.adlAdapter), 1, uintptr(unsafe.Pointer(&milliC))); r == 0 && milliC > 0 && milliC < 150000 {
				tempC = round1Ptr(float64(milliC) / 1000.0)
			}
		}
		if tempC == nil && lhmGPUTemp != nil {
			tempC = round1Ptr(*lhmGPUTemp)
		}
		return GPUInfo{
			Available:   true,
			Name:        ad.Name,
			Vendor:      ad.Vendor,
			Source:      "dxgi+pdh",
			UsagePct:    utilPct,
			TempC:       tempC,
			VRAMUsedMB:  vramUsed,
			VRAMTotalMB: vramTot,
			PowerW:      nil,
			FanPct:      nil,
		}
	}

	return GPUInfo{
		Available: false,
		Name:      "N/A",
		Vendor:    "unknown",
		Source:    "none",
	}
}
