# C3TPM Development Edition, phases 1–3

## Provisioning at boot

Use firmware with the same C3OS partition layout. Back up configuration and important files before testing. Preserve NVS and LittleFS during provisioning. [Build guide](Build.md)

1. When **Not provisioned** appears on the OLED, press and release **OK** within 2.2 seconds to open enrollment. With no input, C3OS continues into development boot.
2. Use **UP/DOWN** to change a digit and **OK** to move forward. Enter the four-digit PIN already configured in C3OS. **ACTION** cancels. Provisioning uses the owner's existing local PIN.
3. Review the software-key and backup screen. Press **OK** for confirmation, then **UP** to authorize the write. Maintain power until it completes.
4. Wait for **Enrollment verified**. On the next boot, **Ready / software** shows the beginning of the device ID. **Ready** indicates a valid C3TPM record. Check the state in RCPM with `tpm status`. [RCPM reference](RCPM.md#subsystem)

Enrollment stops if the PIN configuration is missing. Unknown legacy data outside the first 4 KiB prevents migration. Inspect and preserve the EEPROM contents before deciding how to migrate.

## EEPROM layout

| Range | Purpose |
| --- | --- |
| 0000–0FFF | Legacy logs and settings |
| 1000–11FF | Authenticated partition table |
| 1200–13FF | Random 128-bit identity |
| 1400–23FF | Development policy version |
| 2400–2BFF | Reserved for PCRs |
| 2C00–4BFF | Reserved for sealed storage |
| 4C00–53FF | Reserved for authentication |
| 5400–63FF | Settings in 32 rotating slots |
| 6400–73FF | Legacy recovery records |
| 7400–7FFF | C3-DOS scratch area |

The firmware verifies the table before reading it. The header and legacy areas have fixed locations. Legacy EEPROM write paths restrict changes to scratch after provisioning. The current RCPM shell exposes read-only EEPROM status. The BIOS EEPROM test compares two reads. Settings caches its value in RAM and skips identical writes. Before enrollment, new records use empty blocks in the appropriate legacy area.

The raw 32 KiB pre-enrollment backup is stored at `/c3tpm-pre-v1.bin` on internal LittleFS. It is unencrypted, so keep it private and copy it off-board for an independent backup. Enrollment leaves an existing snapshot intact and stops if it differs from the initial EEPROM contents. NVS holds the software key, ID, backup HMAC, and transaction state. If power fails after the intent is recorded, the next boot can offer to resume with the PIN and confirmation. Resume verifies the backup HMAC and compares areas outside the enrollment slots.

## Recovery and verification

Without an NVS anchor, an absent EEPROM produces a warning and development boot can continue without external storage. With an anchor, a missing EEPROM or invalid metadata stops boot. Reconnect the original chip, check wiring and the I2C bus, then press **OK** to try again. Erasing both NVS and EEPROM removes the records used to recognize earlier provisioning. Retain the old firmware and off-device backups for manual recovery.

From the C3OS root, build `tools/test_c3tpm.cpp` with G++ in C++17 mode and the `src` include path, then run it. The test uses simulated media and MAC functions and injects a failure at each record write position. The device runs an HMAC-SHA256 self-test before inspecting the EEPROM.

On a spare board, test unattended boot, wrong PIN, cancellation before confirmation, settings migration, a stable ID across restart, and missing-chip detection. Test interrupted enrollment only with a separate backup.

The software provider stores the device's trust records in software-accessible media. This edition does not configure eFuses, Secure Boot, flash encryption, measured boot or PCRs, sealed storage, a separate admin account, or Prism integration.
