package main

import (
	"encoding/binary"
	"os"
	"runtime"
	"sort"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

var (
	modNtdll    = syscall.NewLazyDLL("ntdll.dll")
	modKernel32 = syscall.NewLazyDLL("kernel32.dll")
	modPsapi    = syscall.NewLazyDLL("psapi.dll")
	modAdvapi32 = syscall.NewLazyDLL("advapi32.dll")

	procNtQuerySystemInformation          = modNtdll.NewProc("NtQuerySystemInformation")
	procGlobalMemoryStatusEx              = modKernel32.NewProc("GlobalMemoryStatusEx")
	procGetTickCount64                    = modKernel32.NewProc("GetTickCount64")
	procGetComputerNameExW                = modKernel32.NewProc("GetComputerNameExW")
	procGetLogicalProcessorInformationEx  = modKernel32.NewProc("GetLogicalProcessorInformationEx")
	procOpenFileMappingW                  = modKernel32.NewProc("OpenFileMappingW")
	procMapViewOfFile                     = modKernel32.NewProc("MapViewOfFile")
	procUnmapViewOfFile                   = modKernel32.NewProc("UnmapViewOfFile")
	procCloseHandle                       = modKernel32.NewProc("CloseHandle")
	procGetPerformanceInfo                = modPsapi.NewProc("GetPerformanceInfo")
	procRegOpenKeyExW                     = modAdvapi32.NewProc("RegOpenKeyExW")
	procRegQueryValueExW                  = modAdvapi32.NewProc("RegQueryValueExW")
	procRegCloseKey                       = modAdvapi32.NewProc("RegCloseKey")
)

const (
	sysInfoTimeOfDay            = 3
	sysInfoProcess              = 5
	sysInfoProcessorPerformance = 8
	statusInfoLengthMismatch    = 0xC0000004
	winFileTimeUnixEpoch        = 116444736000000000
	mibBytes                    = 1024.0 * 1024.0
)

type sysProcPerfInfo struct {
	IdleTime       int64
	KernelTime     int64 // Includes IdleTime on Windows!
	UserTime       int64
	DpcTime        int64
	InterruptTime  int64
	InterruptCount uint32
	Reserved       uint32
}

// sysTimeOfDayInfo MUST be exactly 48 bytes for NtQuerySystemInformation(3).
type sysTimeOfDayInfo struct {
	BootTime      int64
	CurrentTime   int64
	TimeZoneBias  int64
	TimeZoneId    uint32
	Reserved      uint32
	BootTimeBias  uint64
	SleepTimeBias uint64
}

type unicodeString struct {
	Length        uint16
	MaximumLength uint16
	Buffer        *uint16
}

// sysProcessInfo is exactly 256 bytes on x64 Windows.
type sysProcessInfo struct {
	NextEntryOffset              uint32
	NumberOfThreads              uint32
	WorkingSetPrivateSize        int64
	HardFaultCount               uint32
	NumberOfThreadsHighWatermark uint32
	CycleTime                    uint64
	CreateTime                   int64
	UserTime                     int64
	KernelTime                   int64
	ImageName                    unicodeString
	BasePriority                 int32
	UniqueProcessId              uintptr
	InheritedFromUniqueProcessId uintptr
	HandleCount                  uint32
	SessionId                    uint32
	UniqueProcessKey             uintptr
	PeakVirtualSize              uintptr
	VirtualSize                  uintptr
	PageFaultCount               uint32
	PeakWorkingSetSize           uintptr
	WorkingSetSize               uintptr
	QuotaPeakPagedPoolUsage      uintptr
	QuotaPagedPoolUsage          uintptr
	QuotaPeakNonPagedPoolUsage   uintptr
	QuotaNonPagedPoolUsage       uintptr
	PagefileUsage                uintptr
	PeakPagefileUsage            uintptr
	PrivatePageCount             uintptr
	ReadOperationCount           int64
	WriteOperationCount          int64
	OtherOperationCount          int64
	ReadTransferCount            int64
	WriteTransferCount           int64
	OtherTransferCount           int64
}

type memoryStatusEx struct {
	Length               uint32
	MemoryLoad           uint32
	TotalPhys            uint64
	AvailPhys            uint64
	TotalPageFile        uint64
	AvailPageFile        uint64
	TotalVirtual         uint64
	AvailVirtual         uint64
	AvailExtendedVirtual uint64
}

type performanceInfo struct {
	Cb                uint32
	CommitTotal       uintptr
	CommitLimit       uintptr
	CommitPeak        uintptr
	PhysicalTotal     uintptr
	PhysicalAvailable uintptr
	SystemCache       uintptr
	KernelTotal       uintptr
	KernelPaged       uintptr
	KernelNonpaged    uintptr
	PageSize          uintptr
	HandleCount       uint32
	ProcessCount      uint32
	ThreadCount       uint32
}

type cpuStaticInfo struct {
	Model         string
	BaseMHz       int
	PhysicalCores int
	PCores        int
	ECores        int
	LogicalCores  int
}

func readHostname() string {
	var buf [256]uint16
	sz := uint32(len(buf))
	// ComputerNameDnsHostname = 5
	r, _, _ := procGetComputerNameExW.Call(5, uintptr(unsafe.Pointer(&buf[0])), uintptr(unsafe.Pointer(&sz)))
	if r != 0 && sz > 0 {
		return syscall.UTF16ToString(buf[:sz])
	}
	h, err := os.Hostname()
	if err == nil && h != "" {
		return h
	}
	return "unknown"
}

func readCPUStaticInfo() cpuStaticInfo {
	info := cpuStaticInfo{
		Model:        "Unknown CPU",
		LogicalCores: runtime.NumCPU(),
	}

	// 1. Registry ProcessorNameString and ~MHz
	const hklm = 0x80000002
	const keyRead = 0x20019
	subkey, _ := syscall.UTF16PtrFromString(`HARDWARE\DESCRIPTION\System\CentralProcessor\0`)
	var hKey uintptr
	if r, _, _ := procRegOpenKeyExW.Call(hklm, uintptr(unsafe.Pointer(subkey)), 0, keyRead, uintptr(unsafe.Pointer(&hKey))); r == 0 {
		defer procRegCloseKey.Call(hKey)

		valName, _ := syscall.UTF16PtrFromString("ProcessorNameString")
		var typ uint32
		var buf [256]uint16
		cb := uint32(len(buf) * 2)
		if r2, _, _ := procRegQueryValueExW.Call(hKey, uintptr(unsafe.Pointer(valName)), 0, uintptr(unsafe.Pointer(&typ)), uintptr(unsafe.Pointer(&buf[0])), uintptr(unsafe.Pointer(&cb))); r2 == 0 && cb > 0 {
			name := strings.TrimSpace(syscall.UTF16ToString(buf[:cb/2]))
			if name != "" {
				info.Model = name
			}
		}

		mhzName, _ := syscall.UTF16PtrFromString("~MHz")
		var mhz uint32
		cbMhz := uint32(unsafe.Sizeof(mhz))
		if r3, _, _ := procRegQueryValueExW.Call(hKey, uintptr(unsafe.Pointer(mhzName)), 0, uintptr(unsafe.Pointer(&typ)), uintptr(unsafe.Pointer(&mhz)), uintptr(unsafe.Pointer(&cbMhz))); r3 == 0 && mhz > 0 {
			info.BaseMHz = int(mhz)
		}
	}

	// 2. GetLogicalProcessorInformationEx(RelationProcessorCore = 0)
	var reqLen uint32
	procGetLogicalProcessorInformationEx.Call(0, 0, uintptr(unsafe.Pointer(&reqLen)))
	if reqLen > 0 {
		buf := make([]byte, reqLen)
		if ok, _, _ := procGetLogicalProcessorInformationEx.Call(0, uintptr(unsafe.Pointer(&buf[0])), uintptr(unsafe.Pointer(&reqLen))); ok != 0 {
			var off uint32
			for off+10 <= reqLen {
				rel := binary.LittleEndian.Uint32(buf[off : off+4])
				size := binary.LittleEndian.Uint32(buf[off+4 : off+8])
				if size == 0 || off+size > reqLen {
					break
				}
				if rel == 0 {
					info.PhysicalCores++
					effClass := buf[off+9]
					if effClass > 0 {
						info.PCores++
					} else {
						info.ECores++
					}
				}
				off += size
			}
		}
	}

	if info.PhysicalCores == 0 {
		info.PhysicalCores = info.LogicalCores
	}
	// Non-hybrid CPUs report EfficiencyClass == 0 for every core.
	if info.PCores == 0 {
		info.PCores = info.PhysicalCores
		info.ECores = 0
	}
	return info
}

func readCPUPerf(maxCores int) []sysProcPerfInfo {
	if maxCores < 1 {
		maxCores = 64
	}
	n := maxCores
	if n < runtime.NumCPU() {
		n = runtime.NumCPU()
	}
	buf := make([]sysProcPerfInfo, n)
	var retLen uint32
	elemSize := unsafe.Sizeof(buf[0])
	st, _, _ := procNtQuerySystemInformation.Call(
		sysInfoProcessorPerformance,
		uintptr(unsafe.Pointer(&buf[0])),
		uintptr(n)*elemSize,
		uintptr(unsafe.Pointer(&retLen)),
	)
	if st != 0 {
		return nil
	}
	cnt := int(uintptr(retLen) / elemSize)
	if cnt > len(buf) {
		cnt = len(buf)
	}
	return buf[:cnt]
}

// calcCPUUsage computes overall and per-core utilization (0..100%) from two NtQuerySystemInformation(8) samples.
// Note: KernelTime ALREADY includes IdleTime on Windows.
func calcCPUUsage(prev, cur []sysProcPerfInfo) (float64, []float64) {
	n := len(cur)
	if len(prev) < n {
		n = len(prev)
	}
	cores := make([]float64, n)
	var totIdle, totTotal int64
	for i := 0; i < n; i++ {
		dIdle := cur[i].IdleTime - prev[i].IdleTime
		dKernel := cur[i].KernelTime - prev[i].KernelTime
		dUser := cur[i].UserTime - prev[i].UserTime
		dTotal := dKernel + dUser
		if dIdle < 0 {
			dIdle = 0
		}
		if dTotal > 0 {
			busy := dTotal - dIdle
			if busy < 0 {
				busy = 0
			}
			cores[i] = clamp(float64(busy)/float64(dTotal)*100.0, 0, 100)
			totIdle += dIdle
			totTotal += dTotal
		}
	}
	overall := 0.0
	if totTotal > 0 {
		busy := totTotal - totIdle
		if busy < 0 {
			busy = 0
		}
		overall = clamp(float64(busy)/float64(totTotal)*100.0, 0, 100)
	}
	return overall, cores
}

func readBootAndUptime() (bootTimeStr string, uptimeSec float64) {
	tickMs, _, _ := procGetTickCount64.Call()
	uptimeSec = float64(tickMs) / 1000.0

	var tod sysTimeOfDayInfo
	var retLen uint32
	st, _, _ := procNtQuerySystemInformation.Call(
		sysInfoTimeOfDay,
		uintptr(unsafe.Pointer(&tod)),
		unsafe.Sizeof(tod),
		uintptr(unsafe.Pointer(&retLen)),
	)
	if st == 0 && tod.BootTime > winFileTimeUnixEpoch {
		bootUnix := (tod.BootTime - winFileTimeUnixEpoch) / 10000000
		bootTimeStr = time.Unix(bootUnix, 0).Format("2006-01-02 15:04:05")
		return bootTimeStr, uptimeSec
	}
	// Fallback from current time - uptime
	bootFallback := time.Now().Add(-time.Duration(tickMs) * time.Millisecond)
	return bootFallback.Format("2006-01-02 15:04:05"), uptimeSec
}

func readMemory(pdhPagefilePct float64, hasPdhPagefile bool) MemInfo {
	var ms memoryStatusEx
	ms.Length = uint32(unsafe.Sizeof(ms))
	procGlobalMemoryStatusEx.Call(uintptr(unsafe.Pointer(&ms)))

	var pi performanceInfo
	pi.Cb = uint32(unsafe.Sizeof(pi))
	okPi, _, _ := procGetPerformanceInfo.Call(uintptr(unsafe.Pointer(&pi)), uintptr(pi.Cb))

	totalMB := float64(ms.TotalPhys) / mibBytes
	availMB := float64(ms.AvailPhys) / mibBytes
	usedMB := 0.0
	if ms.TotalPhys >= ms.AvailPhys {
		usedMB = float64(ms.TotalPhys-ms.AvailPhys) / mibBytes
	}
	pct := 0.0
	if totalMB > 0 {
		pct = clamp(usedMB/totalMB*100.0, 0, 100)
	}

	out := MemInfo{
		UsedMB:  usedMB,
		AvailMB: availMB,
		TotalMB: totalMB,
		Pct:     pct,
	}

	if okPi != 0 && pi.PageSize > 0 {
		pageMB := float64(pi.PageSize) / mibBytes
		out.CommitUsedMB = float64(pi.CommitTotal) * pageMB
		out.CommitLimitMB = float64(pi.CommitLimit) * pageMB
		out.CacheMB = float64(pi.SystemCache) * pageMB
		out.ProcCount = pi.ProcessCount
		out.ThreadCount = pi.ThreadCount
		out.HandleCount = pi.HandleCount

		if pi.CommitLimit > pi.PhysicalTotal {
			out.SwapTotalMB = float64(pi.CommitLimit-pi.PhysicalTotal) * pageMB
		}
		if hasPdhPagefile && out.SwapTotalMB > 0 {
			out.SwapUsedMB = clamp(pdhPagefilePct, 0, 100) / 100.0 * out.SwapTotalMB
		} else if out.SwapTotalMB > 0 {
			// Fallback estimate: committed memory exceeding physical RAM, clamped to [0, SwapTotalMB]
			out.SwapUsedMB = clamp(out.CommitUsedMB-out.TotalMB, 0, out.SwapTotalMB)
		}
	} else {
		if ms.TotalPageFile > ms.TotalPhys {
			out.SwapTotalMB = float64(ms.TotalPageFile-ms.TotalPhys) / mibBytes
		}
		out.CommitLimitMB = float64(ms.TotalPageFile) / mibBytes
		if ms.TotalPageFile >= ms.AvailPageFile {
			out.CommitUsedMB = float64(ms.TotalPageFile-ms.AvailPageFile) / mibBytes
		}
		if out.SwapTotalMB > 0 {
			out.SwapUsedMB = clamp(out.CommitUsedMB-out.TotalMB, 0, out.SwapTotalMB)
		}
	}
	return out
}

type rawProcSnap struct {
	PID     uint32
	Name    string
	CPU100  int64
	WSBytes uint64
	PrivWS  int64
	Threads uint32
	State   string
}

func readProcessSnapshot(buf *[]byte) (map[uint32]rawProcSnap, bool) {
	if len(*buf) == 0 {
		*buf = make([]byte, 512*1024)
	}
	for {
		var retLen uint32
		st, _, _ := procNtQuerySystemInformation.Call(
			sysInfoProcess,
			uintptr(unsafe.Pointer(&(*buf)[0])),
			uintptr(len(*buf)),
			uintptr(unsafe.Pointer(&retLen)),
		)
		if st == 0 {
			break
		}
		if uint32(st) == statusInfoLengthMismatch {
			nextSize := len(*buf) * 2
			if int(retLen)+65536 > nextSize {
				nextSize = int(retLen) + 65536
			}
			if nextSize > 64*1024*1024 {
				return nil, false
			}
			*buf = make([]byte, nextSize)
			continue
		}
		return nil, false
	}

	procs := make(map[uint32]rawProcSnap, 320)
	hasHWMonProc := false
	rawBuf := *buf
	bufLen := uintptr(len(rawBuf))
	basePtr := unsafe.Pointer(&rawBuf[0])
	const procStructSize = unsafe.Sizeof(sysProcessInfo{}) // 256 bytes on x64
	const threadStructSize = uintptr(80)                   // SYSTEM_THREAD_INFORMATION on x64

	var off uintptr
	for off+procStructSize <= bufLen {
		p := (*sysProcessInfo)(unsafe.Add(basePtr, off))
		pid := uint32(p.UniqueProcessId)
		name := "System"
		if pid == 0 {
			name = "System Idle Process"
		} else if p.ImageName.Buffer != nil && p.ImageName.Length > 0 {
			u16 := unsafe.Slice(p.ImageName.Buffer, p.ImageName.Length/2)
			name = syscall.UTF16ToString(u16)
		}

		if !hasHWMonProc && (strings.EqualFold(name, "LibreHardwareMonitor.exe") || strings.EqualFold(name, "OpenHardwareMonitor.exe")) {
			hasHWMonProc = true
		}

		// Derive htop-style R/S/T state from inline SYSTEM_THREAD_INFORMATION[] array.
		state := "S"
		nThr := p.NumberOfThreads
		if nThr > 0 {
			anyRunning := false
			allSuspended := true
			maxEnd := bufLen
			if p.NextEntryOffset > 0 && off+uintptr(p.NextEntryOffset) < maxEnd {
				maxEnd = off + uintptr(p.NextEntryOffset)
			}
			for t := uint32(0); t < nThr; t++ {
				tOff := off + procStructSize + uintptr(t)*threadStructSize
				if tOff+threadStructSize > maxEnd {
					allSuspended = false
					break
				}
				tState := binary.LittleEndian.Uint32(rawBuf[tOff+68 : tOff+72])
				wReason := binary.LittleEndian.Uint32(rawBuf[tOff+72 : tOff+76])
				if tState == 1 || tState == 2 || tState == 3 {
					anyRunning = true
					allSuspended = false
					break
				}
				if !(tState == 5 && wReason == 5) {
					allSuspended = false
				}
			}
			if anyRunning {
				state = "R"
			} else if allSuspended {
				state = "T"
			}
		}

		priv := p.WorkingSetPrivateSize
		if priv < 0 {
			priv = 0
		}

		procs[pid] = rawProcSnap{
			PID:     pid,
			Name:    name,
			CPU100:  p.KernelTime + p.UserTime,
			WSBytes: uint64(p.WorkingSetSize),
			PrivWS:  priv,
			Threads: nThr,
			State:   state,
		}

		if p.NextEntryOffset == 0 {
			break
		}
		off += uintptr(p.NextEntryOffset)
	}
	runtime.KeepAlive(rawBuf)
	return procs, hasHWMonProc
}

func buildProcessTable(prev, cur map[uint32]rawProcSnap, dtSec float64, logicalCores int, totalPhysMB float64, maxProcs int) []ProcInfo {
	if len(cur) == 0 {
		return make([]ProcInfo, 0)
	}
	if logicalCores < 1 {
		logicalCores = 1
	}
	elapsed100ns := dtSec * 1e7
	out := make([]ProcInfo, 0, len(cur))

	for pid, p := range cur {
		// Exclude System Idle Process (PID 0) so idle does not hog top CPU!
		if pid == 0 {
			continue
		}
		cpuPct := 0.0
		if elapsed100ns > 0 {
			if old, ok := prev[pid]; ok && p.CPU100 >= old.CPU100 {
				dc := float64(p.CPU100 - old.CPU100)
				cpuPct = clamp(dc/elapsed100ns*100.0/float64(logicalCores), 0, 100)
			}
		}
		memMB := float64(p.WSBytes) / mibBytes
		privMB := float64(p.PrivWS) / mibBytes
		memPct := 0.0
		if totalPhysMB > 0 {
			memPct = clamp(memMB/totalPhysMB*100.0, 0, 100)
		}
		out = append(out, ProcInfo{
			PID:     pid,
			Name:    p.Name,
			CPUPct:  round1(cpuPct),
			MemMB:   round1(memMB),
			PrivMB:  round1(privMB),
			MemPct:  round1(memPct),
			Threads: p.Threads,
			State:   p.State,
		})
	}

	sort.Slice(out, func(i, j int) bool {
		if out[i].CPUPct != out[j].CPUPct {
			return out[i].CPUPct > out[j].CPUPct
		}
		if out[i].MemMB != out[j].MemMB {
			return out[i].MemMB > out[j].MemMB
		}
		return out[i].PID < out[j].PID
	})

	if maxProcs > 0 && len(out) > maxProcs {
		out = out[:maxProcs]
	}
	return out
}
