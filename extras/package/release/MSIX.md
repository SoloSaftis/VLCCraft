# Windows x64 MSIX

The Windows smoke job builds the MSIX from a fresh extraction of the same ZIP used for the MSI, after removing the empty `portable` directory. The application ID is `VLCCraft`, the package name is `SoloSaftis.VLCCraft` and the publisher is `CN=SoloSaftis`. Keep the package identity and publisher stable across upgrades.

The beta workflow names the file `vlccraft-<tag>-win64.msix`. Its four-part Windows version uses the UTC year, month, day and workflow run number. The app retains its own release version. A separate calendar-versioned release can pass its four numeric components directly. Each component must fit in 16 bits and the first must be positive.

To prepare a standalone package directory on any platform with Python 3.10+ and Pillow 11.3.0, run the following from the repository root using a fresh destination.

```sh
python extras/package/release/build-msix.py extracted/VLCCraft --stage msix-stage --version 2026.12.16.1
```

On a disposable Windows runner with the Windows SDK, PowerShell 7, and a Windows build metadata file in `downloads`, use the workflow's `build-msix.ps1` command for staging, packing, signing and verification. It runs SignTool verification, unpacks using MakeAppx and compares each file against the staging tree before recording hashes. Recovery requires both the signed MSIX and the corresponding public CER, with matching checksums. Verify installation, launch and removal separately on Windows Desktop.

## Signing

For a trusted release, configure protected Actions secrets `MSIX_PFX_BASE64` and `MSIX_PFX_PASSWORD` for a password-protected code signing PFX whose subject matches the manifest publisher exactly. Restrict access to trusted release refs and runners. Keep all key material outside the package, checkout, caches, logs and artifacts. The script uses the current user's certificate store and removes its signing key during cleanup. Only the public certificate is exported. The script does not timestamp signatures.

With both secrets absent the job generates a non-exportable, temporary test key and labels the self-signed build in the release notes. It trusts the test certificate in Trusted People on the disposable runner only during verification. A partial credential configuration or a failed signature check stops the job.

A self-signed certificate will require a separate trust decision on each Windows machine. Check the public certificate SHA-256 through an independent trusted channel before considering it for a test system. Never add a test signer to Trusted Root Certification Authorities. Use the portable ZIP when the signer cannot be verified. The next test build will use a different certificate.
