// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"encoding/hex"
	"flag"
	"fmt"
	"net"
	"os"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"
)

const (
	tunSetIFF  = 0x400454ca
	iffTun     = 0x0001
	iffNoPI    = 0x1000
	ifNameSize = 16
)

type ifReq struct {
	name  [ifNameSize]byte
	flags uint16
	pad   [22]byte
}

func openTun(name string) (*os.File, string, error) {
	f, err := os.OpenFile("/dev/net/tun", os.O_RDWR, 0)
	if err != nil {
		return nil, "", err
	}
	var req ifReq
	copy(req.name[:], name)
	req.flags = iffTun | iffNoPI
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, f.Fd(), tunSetIFF, uintptr(unsafe.Pointer(&req)))
	if errno != 0 {
		f.Close()
		return nil, "", errno
	}
	for i, b := range req.name {
		if b == 0 {
			return f, string(req.name[:i]), nil
		}
	}
	return f, string(req.name[:]), nil
}

func xor(buf, key []byte) {
	for i := range buf {
		buf[i] ^= key[i%len(key)]
	}
}

type transferStats struct {
	tx      atomic.Uint64
	rx      atomic.Uint64
	txBytes atomic.Uint64
	rxBytes atomic.Uint64
}

func run(tun *os.File, conn *net.UDPConn, key []byte, seconds int, server bool) error {
	deadline := time.Now().Add(time.Duration(seconds) * time.Second)
	tunPackets := make(chan []byte, 256)
	tunErrors := make(chan error, 1)
	done := make(chan struct{})
	tunFD, err := syscall.Dup(int(tun.Fd()))
	if err != nil {
		return err
	}
	if err := syscall.SetNonblock(tunFD, true); err != nil {
		_ = syscall.Close(tunFD)
		return err
	}
	var closeOnce sync.Once
	stop := func() {
		closeOnce.Do(func() {
			close(done)
			_ = syscall.Close(tunFD)
		})
	}
	defer stop()

	var stats transferStats
	var wg sync.WaitGroup
	wg.Add(3)
	go func() {
		defer wg.Done()
		buf := make([]byte, 64*1024)
		for {
			n, err := syscall.Read(tunFD, buf)
			if err != nil {
				if err == syscall.EAGAIN || err == syscall.EWOULDBLOCK {
					select {
					case <-done:
						return
					case <-time.After(100 * time.Microsecond):
						continue
					}
				}
				select {
				case tunErrors <- err:
				default:
				}
				return
			}
			if n > 0 {
				packet := append([]byte(nil), buf[:n]...)
				select {
				case tunPackets <- packet:
				case <-done:
					return
				}
			}
		}
	}()
	go func() {
		defer wg.Done()
		for {
			var packet []byte
			select {
			case packet = <-tunPackets:
			case <-done:
				return
			}
			xor(packet, key)
			if server {
				if a := peer(); a != nil {
					if _, err := conn.WriteToUDP(packet, a); err != nil {
						select {
						case tunErrors <- err:
						default:
						}
						return
					}
				}
			} else if _, err := conn.Write(packet); err != nil {
				select {
				case tunErrors <- err:
				default:
				}
				return
			}
			stats.tx.Add(1)
			stats.txBytes.Add(uint64(len(packet)))
		}
	}()

	_ = conn.SetReadDeadline(deadline)
	go func() {
		defer wg.Done()
		buf := make([]byte, 64*1024)
		for {
			n, addr, err := conn.ReadFromUDP(buf)
			if err != nil {
				if ne, ok := err.(net.Error); ok && ne.Timeout() {
					return
				}
				select {
				case tunErrors <- err:
				default:
				}
				return
			}
			if server {
				setPeer(addr)
			}
			xor(buf[:n], key)
			if _, err = syscall.Write(tunFD, buf[:n]); err != nil {
				select {
				case tunErrors <- err:
				default:
				}
				return
			}
			stats.rx.Add(1)
			stats.rxBytes.Add(uint64(n))
		}
	}()

	select {
	case err := <-tunErrors:
		stop()
		wg.Wait()
		return err
	case <-time.After(time.Until(deadline)):
		stop()
		wg.Wait()
	}

	fmt.Printf("tx_packets=%d tx_bytes=%d rx_packets=%d rx_bytes=%d\n",
		stats.tx.Load(), stats.txBytes.Load(), stats.rx.Load(), stats.rxBytes.Load())
	return nil
}

var currentPeer *net.UDPAddr
var peerMu sync.RWMutex

func peer() *net.UDPAddr {
	peerMu.RLock()
	defer peerMu.RUnlock()
	if currentPeer == nil {
		return nil
	}
	copy := *currentPeer
	return &copy
}

func setPeer(a *net.UDPAddr) {
	peerMu.Lock()
	currentPeer = a
	peerMu.Unlock()
}
func main() {
	listen := flag.String("listen", "", "UDP listen address")
	connect := flag.String("connect", "", "UDP peer address")
	keyHex := flag.String("key", "", "hex XOR key, length must be non-zero")
	seconds := flag.Int("seconds", 10, "test duration")
	tunName := flag.String("tun", "tun-gso0", "TUN device name")
	flag.Parse()
	if (*listen == "") == (*connect == "") {
		panic("set exactly one of -listen or -connect")
	}
	if len(*keyHex) == 0 || len(*keyHex)%16 != 0 {
		panic("key must be a non-empty multiple of 16 hex characters")
	}
	key, err := hex.DecodeString(*keyHex)
	if err != nil {
		panic(err)
	}
	tun, name, err := openTun(*tunName)
	if err != nil {
		panic(err)
	}
	defer tun.Close()
	fmt.Println("tun=", name)
	server := *listen != ""
	var c *net.UDPConn
	if server {
		addr, e := net.ResolveUDPAddr("udp", *listen)
		if e != nil {
			panic(e)
		}
		c, err = net.ListenUDP("udp", addr)
	} else {
		addr, e := net.ResolveUDPAddr("udp", *connect)
		if e != nil {
			panic(e)
		}
		c, err = net.DialUDP("udp", nil, addr)
	}
	if err != nil {
		panic(err)
	}
	defer c.Close()
	if err = run(tun, c, key, *seconds, server); err != nil {
		panic(err)
	}
}
