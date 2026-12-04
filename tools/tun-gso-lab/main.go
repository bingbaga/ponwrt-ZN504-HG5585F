// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"encoding/hex"
	"errors"
	"flag"
	"fmt"
	"net"
	"os"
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
func run(tun *os.File, conn *net.UDPConn, key []byte, seconds int, server bool) error {
	var tx, rx, txBytes, rxBytes uint64
	deadline := time.Now().Add(time.Duration(seconds) * time.Second)
	tunPackets := make(chan []byte)
	tunErrors := make(chan error, 1)
	tunFD := int(tun.Fd())
	go func() {
		buf := make([]byte, 64*1024)
		for {
			n, err := syscall.Read(tunFD, buf)
			if err != nil {
				tunErrors <- err
				return
			}
			if n > 0 {
				packet := append([]byte(nil), buf[:n]...)
				tunPackets <- packet
			}
		}
	}()
	buf := make([]byte, 64*1024)
	for time.Now().Before(deadline) {
		select {
		case packet := <-tunPackets:
			xor(packet, key)
			if a := peer(conn); server && a != nil {
				_, err := conn.WriteToUDP(packet, a)
				if err != nil {
					return err
				}
			} else if !server {
				if _, err := conn.Write(packet); err != nil {
					return err
				}
			}
			tx++
			txBytes += uint64(len(packet))
		case err := <-tunErrors:
			return err
		default:
		}

		_ = conn.SetReadDeadline(time.Now().Add(20 * time.Millisecond))
		n, addr, err := conn.ReadFromUDP(buf)
		if err == nil && n > 0 {
			xor(buf[:n], key)
			if _, err = syscall.Write(tunFD, buf[:n]); err != nil {
				return err
			}
			rx++
			rxBytes += uint64(n)
			if server {
				setPeer(addr)
			}
		}
		if ne, ok := err.(net.Error); ok && ne.Timeout() {
			err = nil
		}
		if err != nil && !errors.Is(err, os.ErrDeadlineExceeded) {
			return err
		}
	}
	fmt.Printf("tx_packets=%d tx_bytes=%d rx_packets=%d rx_bytes=%d\n", tx, txBytes, rx, rxBytes)
	return nil
}

var currentPeer *net.UDPAddr

func peer(*net.UDPConn) *net.UDPAddr { return currentPeer }
func setPeer(a *net.UDPAddr)         { currentPeer = a }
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
