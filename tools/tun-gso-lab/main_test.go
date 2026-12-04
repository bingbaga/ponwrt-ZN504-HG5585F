package main

import (
	"net"
	"testing"
)

func TestXORSymmetric(t *testing.T) {
	b := []byte("tun gso lab")
	k := []byte("12345678")
	xor(b, k)
	xor(b, k)
	if string(b) != "tun gso lab" {
		t.Fatal(string(b))
	}
}

func TestRunWithTunUsesBlockingRead(t *testing.T) {
	tun, _, err := openTun("tun-gso-test")
	if err != nil {
		t.Skipf("TUN device unavailable: %v", err)
	}
	defer tun.Close()

	addr, err := net.ResolveUDPAddr("udp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	conn, err := net.ListenUDP("udp", addr)
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()

	if err := run(tun, conn, []byte("12345678"), 1, true); err != nil {
		t.Fatalf("run returned an I/O error: %v", err)
	}
}
