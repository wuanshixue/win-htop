package main

import (
	"runtime"
	"strings"
	"syscall"
	"unsafe"
)

var (
	modPdh                         = syscall.NewLazyDLL("pdh.dll")
	procPdhOpenQueryW              = modPdh.NewProc("PdhOpenQueryW")
	procPdhAddEnglishCounterW      = modPdh.NewProc("PdhAddEnglishCounterW")
	procPdhCollectQueryData        = modPdh.NewProc("PdhCollectQueryData")
	procPdhGetFormattedCounterVal  = modPdh.NewProc("PdhGetFormattedCounterValue")
	procPdhGetFormattedCounterArrW = modPdh.NewProc("PdhGetFormattedCounterArrayW")
	procPdhCloseQuery              = modPdh.NewProc("PdhCloseQuery")
)

const (
	pdhFmtDouble      = 0x00000200
	pdhMoreData       = 0x800007D2
	pdhCstatusValid   = 0x00000000
	pdhCstatusNewData = 0x00000001
)

type pdhFmtCounterValue struct {
	CStatus     uint32
	_           uint32
	DoubleValue float64
}

type pdhFmtCounterValueItemW struct {
	SzName   *uint16
	FmtValue pdhFmtCounterValue
}

type pdhThermalReading struct {
	ZoneName string
	TempC    float64
	RawValue float64
	HighPrec bool
}

type pdhCollector struct {
	hQuery         uintptr
	hThermalQuery  uintptr
	hCPUPerf       uintptr
	hPagefile      uintptr
	hThermalHigh   uintptr
	hThermalLow    uintptr
	hGPUEngine     uintptr
	hGPUMemDed     uintptr
	hGPUMemShared  uintptr
	includeGPU     bool
	collectedCount int
	thermalCount   int
}

func newPDHCollector(includeGPU bool) *pdhCollector {
	if err := modPdh.Load(); err != nil {
		return nil
	}
	var hQ uintptr
	r, _, _ := procPdhOpenQueryW.Call(0, 0, uintptr(unsafe.Pointer(&hQ)))
	if r != 0 || hQ == 0 {
		return nil
	}
	p := &pdhCollector{
		hQuery: hQ,
	}
	p.hCPUPerf = p.addCounterTo(p.hQuery, `\Processor Information(_Total)\% Processor Performance`)
	p.hPagefile = p.addCounterTo(p.hQuery, `\Paging File(_Total)\% Usage`)
	if includeGPU {
		p.EnsureGPU()
	}

	// Keep ACPI thermal zone in a separate PDH query so AML _TMP latency never slows hot ticks.
	var hTQ uintptr
	if r2, _, _ := procPdhOpenQueryW.Call(0, 0, uintptr(unsafe.Pointer(&hTQ))); r2 == 0 && hTQ != 0 {
		p.hThermalQuery = hTQ
		p.hThermalHigh = p.addCounterTo(p.hThermalQuery, `\Thermal Zone Information(*)\High Precision Temperature`)
		if p.hThermalHigh == 0 {
			p.hThermalLow = p.addCounterTo(p.hThermalQuery, `\Thermal Zone Information(*)\Temperature`)
		}
	}
	return p
}

func (p *pdhCollector) EnsureGPU() {
	if p == nil || p.hQuery == 0 || p.includeGPU {
		return
	}
	p.hGPUEngine = p.addCounterTo(p.hQuery, `\GPU Engine(*)\Utilization Percentage`)
	p.hGPUMemDed = p.addCounterTo(p.hQuery, `\GPU Adapter Memory(*)\Dedicated Usage`)
	p.hGPUMemShared = p.addCounterTo(p.hQuery, `\GPU Adapter Memory(*)\Shared Usage`)
	p.includeGPU = true
}

func (p *pdhCollector) addCounterTo(hQ uintptr, path string) uintptr {
	u16, err := syscall.UTF16PtrFromString(path)
	if err != nil {
		return 0
	}
	var h uintptr
	r, _, _ := procPdhAddEnglishCounterW.Call(hQ, uintptr(unsafe.Pointer(u16)), 0, uintptr(unsafe.Pointer(&h)))
	if r != 0 {
		return 0
	}
	return h
}

func (p *pdhCollector) Close() {
	if p == nil {
		return
	}
	if p.hQuery != 0 {
		procPdhCloseQuery.Call(p.hQuery)
		p.hQuery = 0
	}
	if p.hThermalQuery != 0 {
		procPdhCloseQuery.Call(p.hThermalQuery)
		p.hThermalQuery = 0
	}
}

func (p *pdhCollector) Collect() bool {
	if p == nil || p.hQuery == 0 {
		return false
	}
	r, _, _ := procPdhCollectQueryData.Call(p.hQuery)
	if r == 0 {
		p.collectedCount++
		return true
	}
	return false
}

func (p *pdhCollector) CollectThermal() bool {
	if p == nil || p.hThermalQuery == 0 || (p.hThermalHigh == 0 && p.hThermalLow == 0) {
		return false
	}
	r, _, _ := procPdhCollectQueryData.Call(p.hThermalQuery)
	if r == 0 {
		p.thermalCount++
		return true
	}
	return false
}

func (p *pdhCollector) readScalar(h uintptr) (float64, bool) {
	if p == nil || h == 0 {
		return 0, false
	}
	var val pdhFmtCounterValue
	r, _, _ := procPdhGetFormattedCounterVal.Call(h, pdhFmtDouble, 0, uintptr(unsafe.Pointer(&val)))
	if r != 0 || (val.CStatus != pdhCstatusValid && val.CStatus != pdhCstatusNewData) {
		return 0, false
	}
	return val.DoubleValue, true
}

type pdhArrayItem struct {
	Name  string
	Value float64
}

func (p *pdhCollector) readArray(h uintptr) []pdhArrayItem {
	if p == nil || h == 0 {
		return nil
	}
	var bufSize uint32
	var itemCount uint32
	r, _, _ := procPdhGetFormattedCounterArrW.Call(
		h, pdhFmtDouble,
		uintptr(unsafe.Pointer(&bufSize)),
		uintptr(unsafe.Pointer(&itemCount)),
		0,
	)
	if uint32(r) != pdhMoreData || bufSize == 0 || bufSize > 16*1024*1024 {
		return nil
	}
	buf := make([]byte, bufSize)
	r, _, _ = procPdhGetFormattedCounterArrW.Call(
		h, pdhFmtDouble,
		uintptr(unsafe.Pointer(&bufSize)),
		uintptr(unsafe.Pointer(&itemCount)),
		uintptr(unsafe.Pointer(&buf[0])),
	)
	if r != 0 || itemCount == 0 {
		return nil
	}
	items := unsafe.Slice((*pdhFmtCounterValueItemW)(unsafe.Pointer(&buf[0])), itemCount)
	out := make([]pdhArrayItem, 0, itemCount)
	for _, it := range items {
		if it.FmtValue.CStatus != pdhCstatusValid && it.FmtValue.CStatus != pdhCstatusNewData {
			continue
		}
		out = append(out, pdhArrayItem{
			Name:  utf16PtrToString(it.SzName),
			Value: it.FmtValue.DoubleValue,
		})
	}
	runtime.KeepAlive(buf)
	return out
}

func (p *pdhCollector) ReadCPUTurboMHz(baseMHz int) int {
	if p == nil || p.collectedCount < 2 || baseMHz <= 0 {
		return baseMHz
	}
	perfPct, ok := p.readScalar(p.hCPUPerf)
	if !ok || perfPct <= 5 || perfPct > 400 {
		return baseMHz
	}
	mhz := int(float64(baseMHz)*perfPct/100.0 + 0.5)
	if mhz < 400 || mhz > 9500 {
		return baseMHz
	}
	return mhz
}

func (p *pdhCollector) ReadPagefilePct() (float64, bool) {
	if p == nil || p.collectedCount < 1 {
		return 0, false
	}
	v, ok := p.readScalar(p.hPagefile)
	if !ok || v < 0 || v > 100 {
		return 0, false
	}
	return v, true
}

func (p *pdhCollector) ReadThermalZones() []pdhThermalReading {
	if p == nil || p.thermalCount < 1 {
		return nil
	}
	var out []pdhThermalReading
	if p.hThermalHigh != 0 {
		for _, it := range p.readArray(p.hThermalHigh) {
			if it.Value <= 0 {
				continue
			}
			out = append(out, pdhThermalReading{
				ZoneName: it.Name,
				TempC:    it.Value/10.0 - 273.15,
				RawValue: it.Value,
				HighPrec: true,
			})
		}
	}
	if len(out) == 0 && p.hThermalLow != 0 {
		for _, it := range p.readArray(p.hThermalLow) {
			if it.Value <= 0 {
				continue
			}
			out = append(out, pdhThermalReading{
				ZoneName: it.Name,
				TempC:    it.Value - 273.15,
				RawValue: it.Value,
				HighPrec: false,
			})
		}
	}
	return out
}

// ReadGPUByLUID returns PDH GPU Engine max engine utilization %, Dedicated VRAM used (MB),
// and Shared GPU memory used (MB) matched to the DXGI adapter's LUID prefix (empty prefix matches all).
func (p *pdhCollector) ReadGPUByLUID(luidPrefix string) (utilPct *float64, dedUsedMB *float64, sharedUsedMB *float64) {
	if p == nil || !p.includeGPU || p.collectedCount < 2 {
		return nil, nil, nil
	}
	luidLower := strings.ToLower(luidPrefix)

	if p.hGPUEngine != 0 {
		byEng := make(map[string]float64)
		matchedAny := false
		for _, it := range p.readArray(p.hGPUEngine) {
			lower := strings.ToLower(it.Name)
			if luidLower != "" && !strings.Contains(lower, luidLower) {
				continue
			}
			matchedAny = true
			eng := "other"
			if idx := strings.Index(lower, "engtype_"); idx >= 0 {
				eng = lower[idx+8:]
			}
			byEng[eng] += it.Value
		}
		if matchedAny {
			maxUtil := 0.0
			for _, v := range byEng {
				if v > maxUtil {
					maxUtil = v
				}
			}
			utilPct = round1Ptr(clamp(maxUtil, 0, 100))
		}
	}

	if p.hGPUMemDed != 0 {
		for _, it := range p.readArray(p.hGPUMemDed) {
			lower := strings.ToLower(it.Name)
			if luidLower != "" && !strings.Contains(lower, luidLower) {
				continue
			}
			dedUsedMB = round1Ptr(it.Value / mibBytes)
			break
		}
	}

	if p.hGPUMemShared != 0 {
		for _, it := range p.readArray(p.hGPUMemShared) {
			lower := strings.ToLower(it.Name)
			if luidLower != "" && !strings.Contains(lower, luidLower) {
				continue
			}
			sharedUsedMB = round1Ptr(it.Value / mibBytes)
			break
		}
	}

	return utilPct, dedUsedMB, sharedUsedMB
}
