//go:build !windows || !amd64

package autolang

func ensureWindowsDLLLoaded() error {
	return nil
}
