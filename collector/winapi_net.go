package main

import (
	"fmt"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"unsafe"
)

var (
	modIphlpapi              = syscall.NewLazyDLL("iphlpapi.dll")
	procGetIfTable2          = modIphlpapi.NewProc("GetIfTable2")
	procFreeMibTable         = modIphlpapi.NewProc("FreeMibTable")
	procGetAdaptersAddresses = modIphlpapi.NewProc("GetAdaptersAddresses")
)

const (
	ifOperStatusUp    = 1
	ifTypeEthernet    = 6
	ifTypeLoopback    = 24
	ifTypePropVirtual = 53
	ifTypeIEEE80211   = 71
	afInet            = 2

	physMedWirelessLan = 1
	physMedNative80211 = 9
	physMed802_3       = 14

	gaaFlagSkipAnycast     = 0x0002
	gaaFlagSkipMulticast   = 0x0004
	gaaFlagSkipDnsServer   = 0x0008
	gaaFlagIncludeGateways = 0x0080
)

// mibIfRow2 matches Windows MIB_IF_ROW2 on x64 (exact size: 1352 bytes).
type mibIfRow2 struct {
	InterfaceLuid               uint64
	InterfaceIndex              uint32
	InterfaceGuid               [16]byte
	Alias                       [257]uint16
	Description                 [257]uint16
	PhysicalAddressLength       uint32
	PhysicalAddress             [32]byte
	PermanentPhysicalAddress    [32]byte
	Mtu                         uint32
	Type                        uint32
	TunnelType                  uint32
	MediaType                   uint32
	PhysicalMediumType          uint32
	AccessType                  uint32
	DirectionType               uint32
	InterfaceAndOperStatusFlags byte // bit0=HardwareInterface, bit1=FilterInterface, bit2=ConnectorPresent
	OperStatus                  uint32
	AdminStatus                 uint32
	MediaConnectState           uint32
	NetworkGuid                 [16]byte
	ConnectionType              uint32
	TransmitLinkSpeed           uint64
	ReceiveLinkSpeed            uint64
	InOctets                    uint64
	InUcastPkts                 uint64
	InNUcastPkts                uint64
	InDiscards                  uint64
	InErrors                    uint64
	InUnknownProtos             uint64
	InUcastOctets               uint64
	InMulticastOctets           uint64
	InBroadcastOctets           uint64
	OutOctets                   uint64
	OutUcastPkts                uint64
	OutNUcastPkts               uint64
	OutDiscards                 uint64
	OutErrors                   uint64
	OutUcastOctets              uint64
	OutMulticastOctets          uint64
	OutBroadcastOctets          uint64
	OutQLen                     uint64
}

type netIfSample struct {
	IfIndex   uint32
	Alias     string
	Desc      string
	Type      uint32
	PhysMed   uint32
	Hardware  bool
	Filter    bool
	Connector bool
	OperUp    bool
	LinkMbps  uint64
	InOctets  uint64
	OutOctets uint64
}

func readAllNetInterfaces() []netIfSample {
	var ptr unsafe.Pointer
	r, _, _ := procGetIfTable2.Call(uintptr(unsafe.Pointer(&ptr)))
	if r != 0 || ptr == nil {
		return nil
	}
	defer procFreeMibTable.Call(uintptr(ptr))

	num := *(*uint32)(ptr)
	rowSize := unsafe.Sizeof(mibIfRow2{})
	base := unsafe.Add(ptr, 8) // 4-byte NumEntries + 4-byte padding for 8-byte aligned InterfaceLuid
	rows := make([]netIfSample, 0, num)
	for i := uint32(0); i < num; i++ {
		row := (*mibIfRow2)(unsafe.Add(base, uintptr(i)*rowSize))
		flags := row.InterfaceAndOperStatusFlags
		operUp := row.OperStatus == ifOperStatusUp
		isFilter := (flags & 0x02) != 0
		if !operUp || isFilter || row.Type == ifTypeLoopback {
			continue
		}
		linkMbps := row.TransmitLinkSpeed / 1_000_000
		if linkMbps == 0 && row.ReceiveLinkSpeed > 0 {
			linkMbps = row.ReceiveLinkSpeed / 1_000_000
		}
		rows = append(rows, netIfSample{
			IfIndex:   row.InterfaceIndex,
			Alias:     syscall.UTF16ToString(row.Alias[:]),
			Desc:      syscall.UTF16ToString(row.Description[:]),
			Type:      row.Type,
			PhysMed:   row.PhysicalMediumType,
			Hardware:  (flags & 0x01) != 0,
			Filter:    false,
			Connector: (flags & 0x04) != 0,
			OperUp:    true,
			LinkMbps:  linkMbps,
			InOctets:  row.InOctets,
			OutOctets: row.OutOctets,
		})
	}
	return rows
}

func isWiFiAdapter(ifType, physMed uint32) bool {
	return ifType == ifTypeIEEE80211 || physMed == physMedNative80211 || physMed == physMedWirelessLan
}

func isPhysicalNetIf(r netIfSample) bool {
	if !r.OperUp || r.Filter || r.Type == ifTypeLoopback || r.Type == ifTypePropVirtual {
		return false
	}
	if isVirtualAdapterHint(r.Alias, r.Desc) {
		return false
	}
	if r.Hardware {
		return true
	}
	// Wi-Fi (IfType=71) & physical Ethernet media may omit Hardware/Connector on some WDI/USB drivers.
	return isWiFiAdapter(r.Type, r.PhysMed) || r.PhysMed == physMed802_3
}

// selectPrimaryNetInterface picks the active physical NIC (Ethernet or Wi-Fi/WLAN, never requiring
// ConnectorPresent on Wi-Fi), matching preferredIfIndex with a clean VM fallback.
func selectPrimaryNetInterface(rows []netIfSample, preferredIfIndex uint32) (netIfSample, bool) {
	chosen, _, _, ok := selectActiveNetInterface(rows, nil, preferredIfIndex, 1.0)
	return chosen, ok
}

// selectActiveNetInterface tracks per-IfIndex live delta rates across all physical NICs (Ethernet + WLAN),
// preferring preferredIfIndex when it carries traffic or all NICs are idle, and switching seamlessly when
// another physical NIC carries live traffic (e.g. Wi-Fi while docked Ethernet is idle).
func selectActiveNetInterface(rows []netIfSample, prevMap map[uint32]netIfSample, preferredIfIndex uint32, dtSec float64) (netIfSample, float64, float64, bool) {
	var phys []netIfSample
	var fallback []netIfSample

	for _, r := range rows {
		if !r.OperUp || r.Filter || r.Type == ifTypeLoopback {
			continue
		}
		if isPhysicalNetIf(r) {
			phys = append(phys, r)
		} else if r.Type != ifTypePropVirtual && !isVirtualAdapterHint(r.Alias, r.Desc) {
			fallback = append(fallback, r)
		}
	}

	pool := phys
	if len(pool) == 0 {
		pool = fallback
	}
	if len(pool) == 0 {
		for _, r := range rows {
			if r.OperUp && !r.Filter && r.Type != ifTypeLoopback {
				pool = append(pool, r)
			}
		}
	}
	if len(pool) == 0 {
		return netIfSample{}, 0, 0, false
	}

	bestIdx := -1
	bestRx, bestTx, bestRate := 0.0, 0.0, -1.0
	prefIdx := -1
	prefRx, prefTx := 0.0, 0.0

	for i, r := range pool {
		prev, hasPrev := prevMap[r.IfIndex]
		rx, tx := calcNetRates(prev, hasPrev, r, dtSec)
		rate := rx + tx
		if preferredIfIndex != 0 && r.IfIndex == preferredIfIndex {
			prefIdx = i
			prefRx, prefTx = rx, tx
		}
		if bestIdx < 0 || rate > bestRate {
			bestIdx = i
			bestRx, bestTx, bestRate = rx, tx, rate
		} else if rate == bestRate {
			b := pool[bestIdx]
			rt := r.InOctets + r.OutOctets
			bt := b.InOctets + b.OutOctets
			if rt > bt || (rt == bt && r.LinkMbps > b.LinkMbps) {
				bestIdx = i
				bestRx, bestTx = rx, tx
			}
		}
	}

	if prefIdx >= 0 && ((prefRx+prefTx) > 0 || bestRate <= 0) {
		return pool[prefIdx], prefRx, prefTx, true
	}
	return pool[bestIdx], bestRx, bestTx, true
}

// calcNetRates computes non-negative RX/TX bytes/sec, safely handling counter resets and interface switches.
func calcNetRates(prev netIfSample, hasPrev bool, cur netIfSample, dtSec float64) (rxBps, txBps float64) {
	if !hasPrev || dtSec <= 0 || prev.IfIndex != cur.IfIndex {
		return 0, 0
	}
	if cur.InOctets >= prev.InOctets {
		rxBps = float64(cur.InOctets-prev.InOctets) / dtSec
	}
	if cur.OutOctets >= prev.OutOctets {
		txBps = float64(cur.OutOctets-prev.OutOctets) / dtSec
	}
	return finiteFloat(rxBps), finiteFloat(txBps)
}

// --- GetAdaptersAddresses structs (x64 Windows) ---

type socketAddress struct {
	Sockaddr       unsafe.Pointer
	SockaddrLength int32
	_              int32
}

type ipAdapterUnicastAddressLH struct {
	Length  uint32
	Flags   uint32
	Next    *ipAdapterUnicastAddressLH
	Address socketAddress
}

type ipAdapterGatewayAddressLH struct {
	Length   uint32
	Reserved uint32
	Next     *ipAdapterGatewayAddressLH
	Address  socketAddress
}

type ipAdapterAddressesLH struct {
	Length                 uint32
	IfIndex                uint32
	Next                   *ipAdapterAddressesLH
	AdapterName            *byte
	FirstUnicastAddress    *ipAdapterUnicastAddressLH
	FirstAnycastAddress    uintptr
	FirstMulticastAddress  uintptr
	FirstDnsServerAddress  uintptr
	DnsSuffix              *uint16
	Description            *uint16
	FriendlyName           *uint16
	PhysicalAddress        [8]byte
	PhysicalAddressLength  uint32
	Flags                  uint32
	Mtu                    uint32
	IfType                 uint32
	OperStatus             uint32
	Ipv6IfIndex            uint32
	ZoneIndices            [16]uint32
	FirstPrefix            uintptr
	TransmitLinkSpeed      uint64
	ReceiveLinkSpeed       uint64
	FirstWinsServerAddress uintptr
	FirstGatewayAddress    *ipAdapterGatewayAddressLH
	Ipv4Metric             uint32
	Ipv6Metric             uint32
}

func sockaddrToIPv4(sa unsafe.Pointer) string {
	if sa == nil {
		return ""
	}
	raw := unsafe.Slice((*byte)(sa), 8)
	family := uint16(raw[0]) | (uint16(raw[1]) << 8)
	if family != afInet {
		return ""
	}
	return fmt.Sprintf("%d.%d.%d.%d", raw[4], raw[5], raw[6], raw[7])
}

// utf16PtrToString scans element-by-element up to NUL (max 512 code units) so it never
// over-slices past the end of a Go heap buffer under -d=checkptr.
func utf16PtrToString(p *uint16) string {
	if p == nil {
		return ""
	}
	var tmp [512]uint16
	base := unsafe.Pointer(p)
	n := 0
	for ; n < len(tmp); n++ {
		v := *(*uint16)(unsafe.Add(base, uintptr(n)*2))
		if v == 0 {
			break
		}
		tmp[n] = v
	}
	return syscall.UTF16ToString(tmp[:n])
}

type ipCandidate struct {
	IfIndex   uint32
	Iface     string
	Desc      string
	IPv4      string
	Gateway   string
	IfType    uint32
	PhysMed   uint32
	Metric    uint32
	Hardware  bool
	Connector bool
}

func isRFC1918(ip string) bool {
	if strings.HasPrefix(ip, "192.168.") || strings.HasPrefix(ip, "10.") {
		return true
	}
	if strings.HasPrefix(ip, "172.") {
		parts := strings.Split(ip, ".")
		if len(parts) == 4 {
			if b, err := strconv.Atoi(parts[1]); err == nil && b >= 16 && b <= 31 {
				return true
			}
		}
	}
	return false
}

func isProxyTunOrCGNAT(ip string) bool {
	if strings.HasPrefix(ip, "198.18.") || strings.HasPrefix(ip, "198.19.") {
		return true
	}
	if strings.HasPrefix(ip, "100.") {
		parts := strings.Split(ip, ".")
		if len(parts) == 4 {
			if b, err := strconv.Atoi(parts[1]); err == nil && b >= 64 && b <= 127 {
				return true
			}
		}
	}
	return false
}

func isVirtualAdapterHint(name, desc string) bool {
	s := strings.ToLower(name + " " + desc)
	keywords := []string{
		"vethernet", "hyper-v", "wsl", "clash", "mihomo", "meta tunnel", "wintun",
		"wireguard", "tailscale", "zerotier", "vmware", "virtualbox", "docker",
		"loopback", "tap-windows", "openvpn", "wi-fi direct", "wifi direct",
		"bluetooth", "wan miniport", "teredo", "isatap", "6to4", "ip-https",
		"virtual adapter", "virtual ethernet", "km-test", "npcap", "microsoft hosted network",
	}
	for _, kw := range keywords {
		if strings.Contains(s, kw) {
			return true
		}
	}
	return false
}

// scoreIPv4Candidate ranks IPv4 candidates to reliably pick real physical LAN/WLAN IPv4
// while rejecting proxy TUN (e.g. FlClash 198.18.0.1 with metric 0) and virtual switches.
func scoreIPv4Candidate(c ipCandidate) int {
	score := 0
	if c.Hardware {
		score += 1000
	}
	if c.Connector || isWiFiAdapter(c.IfType, c.PhysMed) {
		score += 500
	}
	if c.Gateway != "" {
		score += 300
	}
	if isRFC1918(c.IPv4) {
		score += 100
	}
	if isProxyTunOrCGNAT(c.IPv4) {
		score -= 700
	}
	if c.IfType == ifTypePropVirtual {
		score -= 600
	}
	if isVirtualAdapterHint(c.Iface, c.Desc) {
		score -= 500
	}
	metricPenalty := int(c.Metric)
	if metricPenalty > 5000 {
		metricPenalty = 5000
	}
	score -= metricPenalty
	return score
}

func selectPrimaryIP(candidates []ipCandidate) (IPInfo, uint32) {
	if len(candidates) == 0 {
		return IPInfo{IPv4: "N/A", Iface: "", Gateway: ""}, 0
	}
	bestIdx := 0
	bestScore := scoreIPv4Candidate(candidates[0])
	for i := 1; i < len(candidates); i++ {
		sc := scoreIPv4Candidate(candidates[i])
		if sc > bestScore || (sc == bestScore && candidates[i].IfIndex < candidates[bestIdx].IfIndex) {
			bestScore = sc
			bestIdx = i
		}
	}
	best := candidates[bestIdx]
	return IPInfo{
		IPv4:    best.IPv4,
		Iface:   best.Iface,
		Gateway: best.Gateway,
	}, best.IfIndex
}

func readPrimaryIntranetIP(ifRows []netIfSample) (IPInfo, uint32) {
	ifMap := make(map[uint32]netIfSample, len(ifRows))
	for _, r := range ifRows {
		ifMap[r.IfIndex] = r
	}

	flags := uint32(gaaFlagIncludeGateways | gaaFlagSkipAnycast | gaaFlagSkipMulticast | gaaFlagSkipDnsServer)
	bufLen := uint32(32768)
	var buf []byte
	ok := false
	for attempt := 0; attempt < 3; attempt++ {
		buf = make([]byte, bufLen)
		r, _, _ := procGetAdaptersAddresses.Call(
			afInet,
			uintptr(flags),
			0,
			uintptr(unsafe.Pointer(&buf[0])),
			uintptr(unsafe.Pointer(&bufLen)),
		)
		if r == 0 {
			ok = true
			break
		}
		// ERROR_BUFFER_OVERFLOW = 111
		if r == 111 && bufLen > 0 && bufLen <= 4*1024*1024 {
			continue
		}
		return IPInfo{IPv4: "N/A", Iface: "", Gateway: ""}, 0
	}
	if !ok || len(buf) == 0 {
		return IPInfo{IPv4: "N/A", Iface: "", Gateway: ""}, 0
	}

	var candidates []ipCandidate
	cur := (*ipAdapterAddressesLH)(unsafe.Pointer(&buf[0]))
	for cur != nil {
		if cur.OperStatus == ifOperStatusUp && cur.IfType != ifTypeLoopback {
			gw := ""
			for g := cur.FirstGatewayAddress; g != nil; g = g.Next {
				ip := sockaddrToIPv4(g.Address.Sockaddr)
				if ip != "" && ip != "0.0.0.0" {
					gw = ip
					break
				}
			}
			row := ifMap[cur.IfIndex]
			friendly := utf16PtrToString(cur.FriendlyName)
			desc := utf16PtrToString(cur.Description)
			for u := cur.FirstUnicastAddress; u != nil; u = u.Next {
				ip := sockaddrToIPv4(u.Address.Sockaddr)
				if ip == "" || ip == "127.0.0.1" || strings.HasPrefix(ip, "169.254.") {
					continue
				}
				candidates = append(candidates, ipCandidate{
					IfIndex:   cur.IfIndex,
					Iface:     friendly,
					Desc:      desc,
					IPv4:      ip,
					Gateway:   gw,
					IfType:    cur.IfType,
					PhysMed:   row.PhysMed,
					Metric:    cur.Ipv4Metric,
					Hardware:  row.Hardware,
					Connector: row.Connector,
				})
			}
		}
		cur = cur.Next
	}
	runtime.KeepAlive(buf)
	return selectPrimaryIP(candidates)
}
