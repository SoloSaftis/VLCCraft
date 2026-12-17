// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"os"
	"testing"
)

func TestVLCCraftDialog(t *testing.T) {
	dir := t.TempDir()
	t.Setenv("PATH", dir)
	t.Setenv("STATE", dir+"/prompt")
	script := `#!/bin/sh
case "$*" in *--hide-text*) ;; *) exit 2;; esac
if test -f "$STATE"; then echo 0012; else : > "$STATE"; echo bad; fi
`
	path := dir + "/zenity"
	if err := os.WriteFile(path, []byte(script), 0700); err != nil {
		t.Fatal(err)
	}
	value, err := promptDialog("Enter the PIN shown on the receiver: ")
	if err != nil || value != "0012" {
		t.Fatal("PIN retry or leading zero handling failed")
	}
	if err := os.WriteFile(path, []byte("#!/bin/sh\nexit 1\n"), 0700); err != nil {
		t.Fatal(err)
	}
	if _, err := promptDialog("Enter the PIN"); err == nil {
		t.Fatal("cancel accepted")
	}
}
