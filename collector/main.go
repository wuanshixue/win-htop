package main

import (
	"bufio"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"sync"
	"syscall"
	"time"
)

type collectorConfig struct {
	IntervalMs int
	Once       bool
	MaxProcs   int
}

func parseFlags() collectorConfig {
	intervalMs := flag.Int("interval", 1000, "polling interval in milliseconds (250..10000)")
	once := flag.Bool("once", false, "emit one real snapshot after baseline and exit")
	maxProcs := flag.Int("procs", 120, "maximum number of top processes to emit")
	flag.Parse()

	iv := *intervalMs
	if iv < 250 {
		iv = 250
	} else if iv > 10000 {
		iv = 10000
	}
	mp := *maxProcs
	if mp < 1 {
		mp = 1
	} else if mp > 2000 {
		mp = 2000
	}
	return collectorConfig{
		IntervalMs: iv,
		Once:       *once,
		MaxProcs:   mp,
	}
}

type metricsCollector struct {
	cfg       collectorConfig
	hostname  string
	cpuStatic cpuStaticInfo
	bootTime  string

	gpu      *gpuCollector
	pdh      *pdhCollector
	cpuTemp  *cpuTempCollector

	procBuf   []byte
	prevCPU   []sysProcPerfInfo
	prevProcs map[uint32]rawProcSnap
	prevNets  map[uint32]netIfSample
	prevTick  time.Time

	cachedIP      IPInfo
	preferredIfIx uint32
	lastIPProbe   time.Time
}

func newMetricsCollector(cfg collectorConfig) *metricsCollector {
	cpuStatic := readCPUStaticInfo()
	c := &metricsCollector{
		cfg:       cfg,
		hostname:  readHostname(),
		cpuStatic: cpuStatic,
		gpu:       newGPUCollector(),
		cpuTemp:   newCPUTempCollector(cpuStatic.Model),
	}
	c.pdh = newPDHCollector(c.gpu.NeedsPDHGPU())
	c.bootTime, _ = readBootAndUptime()
	return c
}

func (c *metricsCollector) Close() {
	if c.cpuTemp != nil {
		c.cpuTemp.Close()
	}
	if c.pdh != nil {
		c.pdh.Close()
	}
	if c.gpu != nil {
		c.gpu.Close()
	}
}

func (c *metricsCollector) Baseline() {
	now := time.Now()
	c.prevCPU = readCPUPerf(c.cpuStatic.LogicalCores)
	if len(c.prevCPU) > 0 {
		c.cpuStatic.LogicalCores = len(c.prevCPU)
	}
	var hasHWMon bool
	c.prevProcs, hasHWMon = readProcessSnapshot(&c.procBuf)

	ifRows := readAllNetInterfaces()
	c.cachedIP, c.preferredIfIx = readPrimaryIntranetIP(ifRows)
	c.lastIPProbe = now
	c.prevNets = make(map[uint32]netIfSample, len(ifRows))
	for _, r := range ifRows {
		c.prevNets[r.IfIndex] = r
	}
	if c.pdh != nil {
		c.pdh.Collect()
	}
	// Prime CPU temp tier cache during baseline so tick 1 stays sub-5ms.
	c.cpuTemp.Poll(c.pdh, hasHWMon, now)
	c.prevTick = now
}

func (c *metricsCollector) CollectSnapshot() Snapshot {
	t0 := time.Now()
	now := t0
	dtSec := now.Sub(c.prevTick).Seconds()
	if dtSec <= 0.001 {
		dtSec = 0.001
	}

	// 1. PDH collect (CPU Turbo MHz, Pagefile %, ACPI Thermal, optional AMD/Intel GPU)
	if c.pdh != nil {
		c.pdh.Collect()
	}

	// 2. CPU overall + per-core
	curCPU := readCPUPerf(c.cpuStatic.LogicalCores)
	overallCPU, coresPct := calcCPUUsage(c.prevCPU, curCPU)
	if len(curCPU) > 0 {
		c.prevCPU = curCPU
	}
	freqMHz := c.cpuStatic.BaseMHz
	if c.pdh != nil {
		freqMHz = c.pdh.ReadCPUTurboMHz(c.cpuStatic.BaseMHz)
	}

	// 3. Boot time & uptime
	bootStr, uptimeSec := readBootAndUptime()
	if bootStr != "" {
		c.bootTime = bootStr
	}

	// 4. Memory & Swap
	pfPct, hasPF := 0.0, false
	if c.pdh != nil {
		pfPct, hasPF = c.pdh.ReadPagefilePct()
	}
	memInfo := readMemory(pfPct, hasPF)

	// 5. Network RX/TX & periodic Intranet IP re-probe (every 5s)
	ifRows := readAllNetInterfaces()
	if now.Sub(c.lastIPProbe) >= 5*time.Second {
		c.cachedIP, c.preferredIfIx = readPrimaryIntranetIP(ifRows)
		c.lastIPProbe = now
	}
	netInfo := NetInfo{Iface: "N/A"}
	if curNet, rxBps, txBps, ok := selectActiveNetInterface(ifRows, c.prevNets, c.preferredIfIx, dtSec); ok {
		netInfo = NetInfo{
			Iface:        curNet.Alias,
			LinkMbps:     curNet.LinkMbps,
			RxBps:        rxBps,
			TxBps:        txBps,
			RxTotalBytes: curNet.InOctets,
			TxTotalBytes: curNet.OutOctets,
		}
	}
	nextNets := make(map[uint32]netIfSample, len(ifRows))
	for _, r := range ifRows {
		nextNets[r.IfIndex] = r
	}
	c.prevNets = nextNets

	// 6. Process Table (all active non-idle processes + HWMon process detection for Temp Tier 2)
	curProcs, hasHWMonProc := readProcessSnapshot(&c.procBuf)
	procs := buildProcessTable(c.prevProcs, curProcs, dtSec, c.cpuStatic.LogicalCores, memInfo.TotalMB, c.cfg.MaxProcs)
	if curProcs != nil {
		if memInfo.ProcCount == 0 {
			memInfo.ProcCount = uint32(len(curProcs))
		}
		c.prevProcs = curProcs
	}

	// 7. CPU Temp (4-tier fallback) + optional LHM GPU temp
	cpuTempRes, lhmGPUTemp := c.cpuTemp.Poll(c.pdh, hasHWMonProc, now)

	// 8. Multi-GPU (gpus[] + backward-compatible primary gpu)
	gpus, gpuInfo := c.gpu.PollAll(c.pdh, lhmGPUTemp)

	c.prevTick = now
	collectMs := float64(time.Since(t0).Microseconds()) / 1000.0

	snap := Snapshot{
		V:         1,
		TsMs:      now.UnixMilli(),
		LocalTime: now.Format("2006-01-02 15:04:05"),
		TzLabel:   formatTzLabel(now),
		Hostname:  c.hostname,
		BootTime:  c.bootTime,
		UptimeSec: uptimeSec,
		IP:        c.cachedIP,
		CPU: CPUInfo{
			Model:         c.cpuStatic.Model,
			PhysicalCores: c.cpuStatic.PhysicalCores,
			PCores:        c.cpuStatic.PCores,
			ECores:        c.cpuStatic.ECores,
			LogicalCores:  c.cpuStatic.LogicalCores,
			UsagePct:      overallCPU,
			FreqMHz:       freqMHz,
			CoresPct:      coresPct,
			TempC:         cpuTempRes.TempC,
			TempSource:    cpuTempRes.Source,
			TempNote:      cpuTempRes.Note,
		},
		GPU:       gpuInfo,
		GPUs:      gpus,
		Mem:       memInfo,
		Net:       netInfo,
		Procs:     procs,
		CollectMs: collectMs,
	}
	sanitizeSnapshot(&snap)
	return snap
}

func writeSnapshotLine(w *bufio.Writer, snap Snapshot) error {
	b, err := json.Marshal(snap)
	if err != nil {
		return err
	}
	if _, err := w.Write(b); err != nil {
		return err
	}
	if err := w.WriteByte('\n'); err != nil {
		return err
	}
	return w.Flush()
}

func watchStdinEOF(closeStop func()) {
	buf := make([]byte, 256)
	for {
		_, err := os.Stdin.Read(buf)
		if err != nil {
			// io.EOF or closed pipe -> parent exited
			_ = err == io.EOF
			closeStop()
			return
		}
	}
}

func main() {
	cfg := parseFlags()
	col := newMetricsCollector(cfg)
	defer col.Close()

	stopCh := make(chan struct{})
	var stopOnce sync.Once
	closeStop := func() {
		stopOnce.Do(func() { close(stopCh) })
	}

	sigCh := make(chan os.Signal, 1)
	signal.Notify(sigCh, os.Interrupt, syscall.SIGTERM)
	go func() {
		<-sigCh
		closeStop()
	}()

	if !cfg.Once {
		go watchStdinEOF(closeStop)
	}

	col.Baseline()

	// Brief 150ms baseline sleep so the very first emitted frame has real CPU/Net/Process deltas.
	baselineTimer := time.NewTimer(150 * time.Millisecond)
	select {
	case <-baselineTimer.C:
	case <-stopCh:
		baselineTimer.Stop()
		return
	}

	out := bufio.NewWriterSize(os.Stdout, 64*1024)

	// Emit frame 1 immediately.
	if err := writeSnapshotLine(out, col.CollectSnapshot()); err != nil {
		// Broken stdout pipe -> exit cleanly with code 0
		return
	}
	if cfg.Once {
		return
	}

	ticker := time.NewTicker(time.Duration(cfg.IntervalMs) * time.Millisecond)
	defer ticker.Stop()

	for {
		select {
		case <-stopCh:
			return
		case <-ticker.C:
			if err := writeSnapshotLine(out, col.CollectSnapshot()); err != nil {
				// Broken stdout pipe -> exit cleanly with code 0
				return
			}
		}
	}
}

// Keep fmt imported only if needed for fatal errors (helper for diagnostics to stderr)
func logStderr(format string, args ...any) {
	fmt.Fprintf(os.Stderr, format+"\n", args...)
}
