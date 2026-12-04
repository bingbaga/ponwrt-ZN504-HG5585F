package main

import "testing"

func TestXORSymmetric(t *testing.T) {
	b := []byte("tun gso lab")
	k := []byte("12345678")
	xor(b, k)
	xor(b, k)
	if string(b) != "tun gso lab" {
		t.Fatal(string(b))
	}
}
