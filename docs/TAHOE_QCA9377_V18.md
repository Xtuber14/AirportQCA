# QCA9377 Wi-Fi on macOS Tahoe 26.7.3

AirportQCA v18 restored Wi-Fi scanning and reconnection after system sleep on the QCA9377 configuration below. The operator saw both 2.4 GHz and 5 GHz networks in macOS, connected to a saved network, and reported no noticeable loss of internet speed after wake. IORegistry recorded two sleep and wake cycles, successful scan submission, and a connected station. The build is identified by `QCAJoinBuild=tahoe-native-mlme-v18`.

## Tested configuration

| Item | Observed configuration |
| --- | --- |
| Operating system | macOS Tahoe 26.7.3, build `25G342`, `x86_64` |
| Host | Intel Core i5-11400F desktop Hackintosh booted through OpenCore, with SMBIOS `MacPro7,1` |
| Wi-Fi hardware | Qualcomm Atheros QCA9377, PCI `168c:0042`, subsystem `17aa:0901`, PCI revision `0x31` |
| Radio firmware | `firmware-6.bin`, reported version `WLAN.TF.2.1-00021-QCARMSWP-1`, HTT 3.56 |
| Board calibration | `api2-17aa-0901`, EEPROM regulatory pair `0x006c` |
| PCI interrupt mode | MSI |
| Association | WPA2-Personal infrastructure network, 5 GHz channel 48, VHT80 in the live snapshot |
| Network path | Wi-Fi `en1` carried the default route on this host. Interface numbering can vary. |
| Wi-Fi executable UUID | `A169D144-E137-3E73-A642-00630E1D6696` |
| Build tools | Xcode 26.5 (`17F42`), macOS 26.5 SDK |
| Other runtime observations | SIP enabled. The existing `QCABluetoothFirmware.kext` was loaded alongside AirportQCA. |

## Contribution

1. **Tahoe Wi-Fi bring-up.** Connect the native System Settings Wi-Fi flow to the Qualcomm scan, association, and data paths. Apply regulatory and board data to scan and channel selection. Use the driver's station management and WPA2-Personal handshake path with firmware key installation over WMI. Convert NativeWifi and Ethernet frames at the HTT boundary, and add host tests for frame conversion, WPA2 exchanges, key installation, and power-state bookkeeping.
2. **Sleep and wake.** In v17, the controller reported successful power registration, but the expected sleep counter and wake stage never appeared after actual sleep on this host. Wi-Fi stopped finding networks after wake. v18 forwards the Skywalk interface's power callbacks into the controller's existing command gate. The interface quiesces the controller before calling the superclass on power-down and invokes recovery after the superclass on power-up. The gate ignores duplicate transitions from the interface and controller. The recovery path restores PCI state and interrupts, reinitializes firmware, and makes the radio available for scanning and reconnection.
3. **Subsystem-specific board data.** Embed the Lenovo `17aa:0901` board payload alongside the existing firmware and select it by PCI subsystem ID.

## Validation

| Check | Result |
| --- | --- |
| 2.4 GHz and 5 GHz SSID visibility | Both bands detected in the macOS Wi-Fi menu, as reported by the operator |
| Connected station | `QCAJoinState=connected` and `QCAJoinHandshakeOutcome=connected` in the live v18 snapshot |
| Wake recovery | Two completed cycles in the v18 hardware test. `QCASleepCount=2`, `QCAWakeCount=2`, `QCAPowerEventSource=skywalk-interface`, `QCAWakeStage=done`. |
| Scan after wake | `QCAScanCmdRet=0x00000000` and a connected station in the post-wake capture |
| Internet speed | Operator reported near-normal speed and no noticeable drop after wake. The driver reported a 433 Mbps PHY capability estimate for the live 5 GHz link. No measured upload or download rates were recorded. |
| Build reproduction | The rebuilt bundle matched the hardware-tested v18 bundle byte for byte. Executable SHA-256 `219e433e652445b44b97894b7b8a3890a849a775120b043d282773c283d5e9b8`. The live kext UUID matched. |
| Software checks | All four host tests and the OpenCore kext ABI validation passed on the target Tahoe build. |

The 2.4 GHz result covers discovery. The live association snapshot covers 5 GHz. Separate throughput measurements per band, other QCA9377 subsystem IDs, and other macOS builds remain unverified for this contribution. WPA3/SAE and enterprise authentication are outside the tested configuration. This Wi-Fi build exposes no `awdl0` and does not implement AirDrop or AWDL. The contribution leaves the Bluetooth driver sources unchanged.

## Build and verify

Use Xcode or Command Line Tools with a macOS SDK containing the Kernel.framework headers, plus `make`, `xxd`, and Python 3. Run from the repository root. The ABI validator reads the boot kernel collection of the running macOS installation.

```sh
sw_vers
xcodebuild -version
xcrun --show-sdk-path
make -C kext -j4 BUILD_DIR=../build/contribution-v18 QCA_SCAN_TEST=ath10k-join airport
plutil -lint build/contribution-v18/AirportQCA.kext/Contents/Info.plist
dwarfdump --uuid build/contribution-v18/AirportQCA.kext/Contents/MacOS/AirportQCA
shasum -a 256 build/contribution-v18/AirportQCA.kext/Contents/MacOS/AirportQCA
PYTHONDONTWRITEBYTECODE=1 python3 tools/kextabi/validate.py \
  build/contribution-v18/AirportQCA.kext/Contents/MacOS/AirportQCA
```

Run the four host tests from the same checkout.

```sh
(
  set -e
  qca_test_dir=$(mktemp -d)
  trap 'rm -rf "$qca_test_dir"' EXIT
  for source in tools/wpa2/test_*.cpp; do
    name=$(basename "$source" .cpp)
    clang++ -std=c++17 -DQCA_NATIVE_JOIN_TEST=1 \
      -I kext/AirportQCA/hw -I kext/AirportQCA/include \
      "$source" -o "$qca_test_dir/$name"
    "$qca_test_dir/$name"
  done
)
```

## Repeat the OpenCore hardware test

1. Keep a bootable copy of the current EFI. In a separate test EFI, replace only `EFI/OC/Kexts/AirportQCA.kext` and retain its existing `Kernel > Add` entry.
2. Boot the test EFI and compare the loaded Wi-Fi UUID with the executable UUID. Open the macOS Wi-Fi menu, verify that networks on both bands appear, and connect to a saved WPA2-Personal network.
3. Run the same upload and download check before sleep and after wake. If measuring throughput, record the AP channel, test method, and the actual results for each band.
4. Let the machine enter system sleep and repeat wake, scan, and reconnection at least twice. Capture the following diagnostics after each wake and before rebooting if a test fails. Check for a successful wake stage, the sleep and wake counters increasing together, and a connected station through the Wi-Fi route.

```sh
kmutil showloaded | grep -E 'AirportQCA|QCABluetoothFirmware'
ioreg -l -w0 | grep -E '"QCA(JoinBuild|JoinState|JoinHandshakeOutcome|PowerEventSource|SleepCount|WakeCount|WakeStage|ScanCmdRet)"'
route -n get default | grep 'interface:'
```

## Board data provenance

The contributed [board payload](../firmware/ath10k/QCA9377/hw1.0/board-17aa-0901.bin) is the 8,124-byte entry keyed by `bus=pci,vendor=168c,device=0042,subsystem-vendor=17aa,subsystem-device=0901` in the pinned linux-firmware [QCA9377 board-2.bin](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/bb5d129bceaab319f8041637e7da9dc4d239c228/ath10k/QCA9377/hw1.0/board-2.bin). The extracted entry matched the committed payload with SHA-256 `34a25b4120d7c1a9bf9c4136ccf9ce0abe95fd8ab367fe0f1707b1674a8ef673`. See the [linux-firmware WHENCE entry](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware.git/+/bb5d129bceaab319f8041637e7da9dc4d239c228/WHENCE) and the [bundled Qualcomm firmware license](../firmware/ath10k/LICENSE.QualcommAtheros_ath10k).
