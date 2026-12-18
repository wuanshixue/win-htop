package main

import (
	"fmt"
	"math"
	"time"
)

// Snapshot matches the locked NDJSON schema v1 consumed by win-htop.
// IMPORTANT: Never use omitempty; scriptc runtime-checks JSON.parse() fields strictly.
// Only cpu.temp_c and gpu.{usage_pct,temp_c,vram_used_mb,vram_total_mb,power_w,fan_pct} may be null.
type Snapshot struct {
	V         int        `json:"v"`
	TsMs      int64      `json:"ts_ms"`
	LocalTime string     `json:"local_time"`
	TzLabel   string     `json:"tz_label"`
	Hostname  string     `json:"hostname"`
	BootTime  string     `json:"boot_time"`
	UptimeSec float64    `json:"uptime_sec"`
	IP        IPInfo      `json:"ip"`
	CPU       CPUInfo     `json:"cpu"`
	GPU       GPUInfo     `json:"gpu"`
	GPUs      []GPUDevice `json:"gpus"`
	Mem       MemInfo     `json:"mem"`
	Net       NetInfo    `json:"net"`
	Procs     []ProcInfo `json:"procs"`
	CollectMs float64    `json:"collect_ms"`
}

type IPInfo struct {
	IPv4    string `json:"ipv4"`
	Iface   string `json:"iface"`
	Gateway string `json:"gateway"`
}

type CPUInfo struct {
	Model         string    `json:"model"`
	PhysicalCores int       `json:"physical_cores"`
	PCores        int       `json:"p_cores"`
	ECores        int       `json:"e_cores"`
	LogicalCores  int       `json:"logical_cores"`
	UsagePct      float64   `json:"usage_pct"`
	FreqMHz       int       `json:"freq_mhz"`
	CoresPct      []float64 `json:"cores_pct"`
	TempC         *float64  `json:"temp_c"`
	TempSource    string    `json:"temp_source"`
	TempNote      string    `json:"temp_note"`
}

type GPUInfo struct {
	Available   bool     `json:"available"`
	Name        string   `json:"name"`
	Vendor      string   `json:"vendor"`
	Source      string   `json:"source"`
	UsagePct    *float64 `json:"usage_pct"`
	TempC       *float64 `json:"temp_c"`
	VRAMUsedMB  *float64 `json:"vram_used_mb"`
	VRAMTotalMB *float64 `json:"vram_total_mb"`
	PowerW      *float64 `json:"power_w"`
	FanPct      *float64 `json:"fan_pct"`
}

type GPUDevice struct {
	Index       int      `json:"index"`
	Name        string   `json:"name"`
	Vendor      string   `json:"vendor"`
	Kind        string   `json:"kind"`
	Source      string   `json:"source"`
	UsagePct    *float64 `json:"usage_pct"`
	TempC       *float64 `json:"temp_c"`
	VRAMUsedMB  *float64 `json:"vram_used_mb"`
	VRAMTotalMB *float64 `json:"vram_total_mb"`
	SharedVRAM  bool     `json:"shared_vram"`
	PowerW      *float64 `json:"power_w"`
	FanPct      *float64 `json:"fan_pct"`
}

type MemInfo struct {
	UsedMB        float64 `json:"used_mb"`
	AvailMB       float64 `json:"avail_mb"`
	TotalMB       float64 `json:"total_mb"`
	Pct           float64 `json:"pct"`
	CommitUsedMB  float64 `json:"commit_used_mb"`
	CommitLimitMB float64 `json:"commit_limit_mb"`
	SwapUsedMB    float64 `json:"swap_used_mb"`
	SwapTotalMB   float64 `json:"swap_total_mb"`
	CacheMB       float64 `json:"cache_mb"`
	ProcCount     uint32  `json:"proc_count"`
	ThreadCount   uint32  `json:"thread_count"`
	HandleCount   uint32  `json:"handle_count"`
}

type NetInfo struct {
	Iface        string  `json:"iface"`
	LinkMbps     uint64  `json:"link_mbps"`
	RxBps        float64 `json:"rx_bps"`
	TxBps        float64 `json:"tx_bps"`
	RxTotalBytes uint64  `json:"rx_total_bytes"`
	TxTotalBytes uint64  `json:"tx_total_bytes"`
}

type ProcInfo struct {
	PID     uint32  `json:"pid"`
	Name    string  `json:"name"`
	CPUPct  float64 `json:"cpu_pct"`
	MemMB   float64 `json:"mem_mb"`
	PrivMB  float64 `json:"priv_mb"`
	MemPct  float64 `json:"mem_pct"`
	Threads uint32  `json:"threads"`
	State   string  `json:"state"`
}

func finiteFloat(v float64) float64 {
	if math.IsNaN(v) || math.IsInf(v, 0) {
		return 0
	}
	return v
}

func round1(v float64) float64 {
	v = finiteFloat(v)
	return math.Round(v*10) / 10
}

func round1Ptr(v float64) *float64 {
	if math.IsNaN(v) || math.IsInf(v, 0) {
		return nil
	}
	r := math.Round(v*10) / 10
	return &r
}

func clamp(v, lo, hi float64) float64 {
	v = finiteFloat(v)
	if v < lo {
		return lo
	}
	if v > hi {
		return hi
	}
	return v
}

func formatTzLabel(t time.Time) string {
	_, offset := t.Zone()
	sign := "+"
	if offset < 0 {
		sign = "-"
		offset = -offset
	}
	hours := offset / 3600
	mins := (offset % 3600) / 60
	return fmt.Sprintf("UTC%s%02d:%02d", sign, hours, mins)
}

// sanitizeSnapshot guarantees non-nil slices and finite numbers across the entire payload.
func sanitizeSnapshot(s *Snapshot) {
	s.V = 1
	s.UptimeSec = round1(math.Max(0, finiteFloat(s.UptimeSec)))
	s.CollectMs = round1(math.Max(0, finiteFloat(s.CollectMs)))

	s.CPU.UsagePct = round1(clamp(s.CPU.UsagePct, 0, 100))
	if s.CPU.CoresPct == nil {
		s.CPU.CoresPct = make([]float64, 0)
	} else {
		for i := range s.CPU.CoresPct {
			s.CPU.CoresPct[i] = round1(clamp(s.CPU.CoresPct[i], 0, 100))
		}
	}
	if s.CPU.TempC != nil {
		if math.IsNaN(*s.CPU.TempC) || math.IsInf(*s.CPU.TempC, 0) {
			s.CPU.TempC = nil
		} else {
			v := round1(*s.CPU.TempC)
			s.CPU.TempC = &v
		}
	}

	sanitizeOptFloat(&s.GPU.UsagePct, 0, 100)
	sanitizeOptFloat(&s.GPU.TempC, -20, 150)
	sanitizeOptFloat(&s.GPU.VRAMUsedMB, 0, 1e9)
	sanitizeOptFloat(&s.GPU.VRAMTotalMB, 0, 1e9)
	sanitizeOptFloat(&s.GPU.PowerW, 0, 1e5)
	sanitizeOptFloat(&s.GPU.FanPct, 0, 100)

	if s.GPUs == nil {
		s.GPUs = make([]GPUDevice, 0)
	} else {
		for i := range s.GPUs {
			sanitizeOptFloat(&s.GPUs[i].UsagePct, 0, 100)
			sanitizeOptFloat(&s.GPUs[i].TempC, -20, 150)
			sanitizeOptFloat(&s.GPUs[i].VRAMUsedMB, 0, 1e9)
			sanitizeOptFloat(&s.GPUs[i].VRAMTotalMB, 0, 1e9)
			sanitizeOptFloat(&s.GPUs[i].PowerW, 0, 1e5)
			sanitizeOptFloat(&s.GPUs[i].FanPct, 0, 100)
			if s.GPUs[i].Kind == "" {
				s.GPUs[i].Kind = "discrete"
			}
			if s.GPUs[i].Vendor == "" {
				s.GPUs[i].Vendor = "unknown"
			}
			if s.GPUs[i].Source == "" {
				s.GPUs[i].Source = "none"
			}
		}
	}

	s.Mem.UsedMB = round1(math.Max(0, finiteFloat(s.Mem.UsedMB)))
	s.Mem.AvailMB = round1(math.Max(0, finiteFloat(s.Mem.AvailMB)))
	s.Mem.TotalMB = round1(math.Max(0, finiteFloat(s.Mem.TotalMB)))
	s.Mem.Pct = round1(clamp(s.Mem.Pct, 0, 100))
	s.Mem.CommitUsedMB = round1(math.Max(0, finiteFloat(s.Mem.CommitUsedMB)))
	s.Mem.CommitLimitMB = round1(math.Max(0, finiteFloat(s.Mem.CommitLimitMB)))
	s.Mem.SwapUsedMB = round1(math.Max(0, finiteFloat(s.Mem.SwapUsedMB)))
	s.Mem.SwapTotalMB = round1(math.Max(0, finiteFloat(s.Mem.SwapTotalMB)))
	s.Mem.CacheMB = round1(math.Max(0, finiteFloat(s.Mem.CacheMB)))

	s.Net.RxBps = round1(math.Max(0, finiteFloat(s.Net.RxBps)))
	s.Net.TxBps = round1(math.Max(0, finiteFloat(s.Net.TxBps)))

	if s.Procs == nil {
		s.Procs = make([]ProcInfo, 0)
	} else {
		for i := range s.Procs {
			s.Procs[i].CPUPct = round1(clamp(s.Procs[i].CPUPct, 0, 100))
			s.Procs[i].MemMB = round1(math.Max(0, finiteFloat(s.Procs[i].MemMB)))
			s.Procs[i].PrivMB = round1(math.Max(0, finiteFloat(s.Procs[i].PrivMB)))
			s.Procs[i].MemPct = round1(clamp(s.Procs[i].MemPct, 0, 100))
			if s.Procs[i].State == "" {
				s.Procs[i].State = "S"
			}
		}
	}
}

func sanitizeOptFloat(p **float64, lo, hi float64) {
	if *p == nil {
		return
	}
	v := **p
	if math.IsNaN(v) || math.IsInf(v, 0) {
		*p = nil
		return
	}
	v = round1(clamp(v, lo, hi))
	*p = &v
}
