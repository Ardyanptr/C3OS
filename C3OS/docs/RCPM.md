# C3OS Recovery Command Prompt Mode (RCPM)

Open the ESP32-C3 boot menu, press ACTION to highlight RCPM and press OK.
Use a trusted serial terminal at 115200 baud. Send lines with LF, CR or CRLF.
Serial input is local physical administration. The console does not implement
remote access or an additional login. Disable terminal logging and local echo
when entering secrets. The OLED shows the last command name and its status.
The console can run without a mounted filesystem or the desktop scheduler.

## First session

```text
help
help wifi
wifi connect --help
hwinfo -v
bootlog --limit 10
selftest --verbose
fs info
dir /cfg
ec status
wifi connect --ssid "ARDYAN" --ask-pass --verbose --timeout 60000
net diagnose
dns lookup github.com
wifi disconnect
exit
```

Wait for the password prompt before typing a password. For a confirmation prompt
type uppercase YES on a separate line. Anything else cancels. ACTION cancels
a polling command or leaves the idle console. Ctrl-C works over serial. During
a button test use Ctrl-C because ACTION is being measured. Returning to the menu
restores the entry CPU speed, resets an overridden OLED contrast to 200, stops
the temporary monitor and closes the recovery station. If RCPM unmounted storage,
it tries to remount without formatting before returning.

## Syntax and output

Use up to 255 bytes per line and 32 tokens including command words. Use single
or double quotes, backslash escapes outside single quotes, or --key=value for a
value starting with a dash. Options follow the command path. The first value
option can be positional where the schema starts with a value. Use -- to end
option recognition. Command words are case insensitive. Option names, service
names and values are case sensitive. Repeated options and unknown arguments fail.
Tab completes a unique command prefix. ANSI up/down recalls six command names.
Arguments and Wi-Fi join commands are excluded. Command input is not echoed by
the firmware. Use a line editor on the host for ordinary text.

| Global options | Behavior |
| --- | --- |
| `-h --help` | Print syntax without execution. In serial help, ! is required, ? optional, + a switch. |
| `-v --verbose` | Additional measurements where available. |
| `-q --quiet` | Keep errors, prompts and final status. Mutually exclusive with verbose. |
| `-j --json` | Newline-delimited objects with elapsed ms, tag and message. The last object includes numeric status and dry_run. |
| `-t --timeout MS` | 100..120000, default 10000. Wi-Fi connect and reconnect allow 120 seconds per prompt, then start the full connection timeout. Other commands include prompts. Button test defaults to duration plus 500 ms. |
| `-n --dry-run` | Skip changes, credential prompts and active probes. Read-only queries can still run. Does not guarantee that a device, credential or destination will work. |

Status codes are 0 success, 1 operation failure, 2 usage, 3 unavailable,
4 cancelled and 5 timed out. Follow streams end on cancellation or deadline.
Output timestamps measure time from command dispatch. The serial boot banner,
driver messages, legacy VM loader messages, input editing and errors before
recognizing --json can still be plain text. A host parser should select
RCPM JSON records. Control characters are sanitized. The timer is cooperative.
Synchronous SDK calls such as flash verification and driver initialization
can exceed it. An already committed change is not rolled back by cancellation.

## Scope and limits

* Hardware uses the existing pin definitions and shared I2C lock. EEPROM info
  reports configured size after an ACK. I2C addresses 0x08 through 0x77 are
  probed without payload. The memory test reserves 16 KiB of free heap and
  checks only its own allocation. Power profiles affect clock speed only.
  Config is a session overlay for frequency and contrast. It does not rewrite
  settings, login configuration or TPM records.
* Bootlog and EC history show up to 16 locally observed C3EC boot stages.
  The host protocol excludes the Pico history partition. Limits are 1..100,
  default 20. Dmesg shows up to 24 command names and outcomes for the session,
  default 20 with all levels. Follow additionally observes EC link changes.
  There is no complete kernel log. Crash reads numeric metadata for at most
  one existing report. PS lists app processes and the FreeRTOS task count.
* RCPM registers WiFiMonitor stopped when the preboot registry is empty.
  Only this service can be started or cooperatively stopped. Essential services
  cannot be terminated. Safe and normal boot use the existing boot paths.
  Shutdown uses deep sleep. Integrity verifies the running ESP image using
  the SDK. It does not attest the filesystem or prove firmware provenance.
  Selftest checks the app image, heap and filesystem capacity. EC and TPM
  status are advisory. Prism reports live slots only when already initialized.
  MemFusion reads the stored settings record without starting a swap engine.
  VM load accepts existing .bin files under /c3vm. C3VM execution is separate
  from the RCPM session.
* LittleFS has a shell-level read-only policy by default. The underlying
  Arduino mount is shared with OS components and is not a physical write
  blocker. Mount failure never requests formatting. FS check reads root
  entries and capacity only. Paths use printable ASCII, up to 95 bytes,
  without dot components, repeated separators or backslashes. Use cd / to
  go back to the root. Directory listings and metadata are visible elsewhere.
  File reads and hashing are limited to /init.lua and /recovery-data contents.
  Type emits sanitized text chunks up to 160 bytes. Copy verifies SHA256
  before rename and reserves 8192 bytes. A stale hidden .copy staging file
  after power loss blocks further copies pending manual storage inspection.
* Writes require fs mount --writable and are confined to /recovery-data.
  Create the directory first. A copy may also import /init.lua. No overwrite,
  recursive deletion, raw EEPROM edits or partition writes. Backup copies
  immediate regular files into a new direct child directory. Restore skips
  existing names. This is a same-volume file snapshot, not a system or
  security backup. Interruption can leave a partial set of verified files.
  The unrestricted legacy deploy, stress, EEPROM editing and automatic Lua
  plugin execution paths are not exposed in this recovery shell.

```text
fs mount --writable
mkdir /recovery-data
cd /recovery-data
cp --source /init.lua --destination example.txt
hash example.txt
backup --destination snapshot
restore --source snapshot --dry-run
fs mount --readonly
```

## C3NET

Use only your own station and authorized endpoints. The recovery session
will not take over an existing radio. Passive scans display at most 64 results.
The Arduino driver buffers its own scan results. Wi-Fi profile operations can
start the station. The driver exposes one current profile. Unsaved joins use
RAM. Saving requires confirmation and reconnects after association. Forget
requires an exact match with the driver profile. Reopen RCPM to load a saved
profile if a RAM profile is active. No credential is included in the shell
history, event ring or diagnostic records. Prefer --ask-pass. Inline --pass
may be recorded by your host terminal. The firmware wipes temporary credential
buffers. The Wi-Fi driver maintains its own credentials. The partition layout
is unchanged.

SSID length is 1..32 bytes. Omit password options for an open AP. Supply
either --ask-pass or --pass for a WPA2-or-newer personal network (8..63 bytes).
Hidden selects an all-channel directed connection attempt. The normal driver
handles discovery internally. Verbose mode reports observed events and numeric
disconnect reasons. A missing event is not synthesized. The event ring stores
50 entries. Logs default to 20, limit 1..50. RSSI interval defaults to 1000 ms.
Pass --follow for repeated samples.

DHCP is the default. Static configuration requires IPv4 address, gateway and
contiguous subnet mask, with a distinct gateway on the same subnet. DNS defaults
to the gateway for static mode. Addressing and resolver changes are runtime
settings. DHCP renew requests a client restart without promising a lease.
Diagnosis checks link, local addressing, gateway and DNS configuration.
ARP reports up to 16 cached station neighbors. Route shows the default
interface and gateway. The SDK disables lwIP statistics. TCP, UDP, IP and
stack counters and stack memory totals report unavailable. Wi-Fi stats
reports link measurements only.

DNS resolves a single IPv4 endpoint. Ping sends at most ten unicast echoes.
HTTPS HEAD accepts https://host/path on port 443 without redirects, credentials
or fragments and returns the HTTP status only. TLS checks the hostname, device
time and SDK trust roots. It fails closed without a usable clock or trust
bundle. NTP status only reads the clock and SNTP state. TCP ports are 1..65535.
Use tls info --host example.com --keep to retain one verified TLS handle.
Socket id 1 names only that handle, never an OS file descriptor. Listings
describe ownership, not peer liveness. Close or leave recovery to release it.
No interface enumerates or closes another component's sockets.

## Verification

From C3OS run the following. Run the C++ executable after compilation.

```text
g++ -std=c++17 -Wall -Wextra -Isrc tools/test_rcpm.cpp -o test_rcpm
python tools/test_rcpm_console.py
pio run
```

Host tests use simulated failures and serial input. On hardware, check an
offline boot, an absent Pico, malformed commands, cancellation during a scan,
read-only denial, reboot confirmation and return to normal and safe boot.
Use a disposable test volume to exercise mount failure and snapshot restore.

## Command reference

Brackets indicate optional options. YES marks an explicit confirmation.

<!-- generated by tools/rcpm_reference.py -->

### Shell

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `help [--command COMMAND]` | List commands or help for a prefix |  |
| `exit` | Return to boot targets |  |
| `cls` | Clear terminal |  |
| `history` | Show recent command names |  |
| `boot --mode MODE` | Return to boot path: normal or safe | YES |
| `reboot` | Restart ESP32-C3 | YES |
| `shutdown` | Enter deep sleep until reset | YES |

### Hardware

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `hwinfo` | Chip, clock and flash |  |
| `cpu info` | Current frequency |  |
| `cpu set --frequency FREQUENCY` | 80 or 160 MHz for this session |  |
| `mem info` | Heap usage |  |
| `mem` | Heap usage |  |
| `mem test --size SIZE` | Test 1..16384 allocated bytes |  |
| `i2c scan` | Probe normal 7-bit addresses |  |
| `i2cscan` | Alias for i2c scan |  |
| `i2c status` | Bus pins and mutex |  |
| `eeprom info` | Probe AT24C256 without reading data |  |
| `eeprom` | Alias for eeprom info |  |
| `sensor list` | Built-in sensors |  |
| `sensor test --name NAME` | temperature (chip, not ambient) |  |
| `display test [--pattern PATTERN]` | checkerboard for one second |  |
| `display set --contrast CONTRAST` | OLED 1..255 |  |
| `button test [--duration DURATION]` | 1..60 seconds, default 10 |  |
| `power status` | Clock and reset reason |  |
| `power set --profile PROFILE` | balanced (80 MHz) or performance (160 MHz) |  |

### System

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `ver` | OS and SDK versions |  |
| `kernel info` | Kernel and reset reason |  |
| `bootlog [--limit LIMIT]` | Available boot records, last 20 by default |  |
| `dmesg [--level LEVEL] [--follow] [--limit LIMIT]` | Recovery events, level error or info |  |
| `crash list` | Latest saved crash metadata |  |
| `crash info --id ID` | Latest record, id 1 |  |
| `ps` | Application processes and task count |  |
| `service list` | Registered services |  |
| `service status --name NAME` | Registered service state |  |
| `service start --name NAME` | Registered WiFiMonitor only | YES |
| `service stop --name NAME` | Cooperative WiFiMonitor only | YES |
| `service restart --name NAME` | Cooperative WiFiMonitor only | YES |
| `integrity check` | Read-only app image verification |  |
| `config list` | Session settings |  |
| `config get --key KEY` | contrast or frequency |  |
| `config set --key KEY --value VALUE` | Session contrast 1..255 or frequency 80/160 |  |
| `config validate` | Check session settings |  |
| `selftest` | Image, heap, filesystem and optional peripherals |  |

### Subsystem

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `ec status` | C3EC link |  |
| `ec history [--limit LIMIT]` | Local C3EC stages only, last 16 maximum |  |
| `tpm status` | C3TPM state only |  |
| `nvram info` | Read-only storage status |  |
| `prism list` | Live slots when engine active |  |
| `prism status --id ID` | Live slot 1..6 |  |
| `vm status` | C3VM execution state |  |
| `vm start` | Start loaded C3VM | YES |
| `vm stop` | Stop C3VM | YES |
| `vm load --file FILE` | Load a C3VM binary from /c3vm | YES |
| `memfusion status` | Settings and C3EC link availability |  |

### Storage

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `fs info` | LittleFS occupancy and shell policy |  |
| `fs check` | Read root entries and check capacity |  |
| `fs mount [--readonly] [--writable]` | Default read-only, writes only under /recovery-data |  |
| `fs unmount` | Unmount idle recovery filesystem | YES |
| `dir [--path PATH]` | List directory, default cwd |  |
| `cd --path PATH` | Change directory |  |
| `pwd` | Current directory |  |
| `type --file FILE` | Print text in recovery area or /init.lua |  |
| `stat --file FILE` | File type and size |  |
| `hash --file FILE [--algorithm ALGORITHM]` | SHA256, default sha256 |  |
| `mkdir --path PATH` | Create recovery directory |  |
| `cp --source SOURCE --destination DESTINATION` | Copy one file without overwrite |  |
| `mv --source SOURCE --destination DESTINATION` | Move without overwrite | YES |
| `rm --path PATH` | Remove one recovery file | YES |
| `backup --destination DESTINATION` | Snapshot flat /recovery-data into a new directory |  |
| `restore --source SOURCE` | Restore missing files from a flat snapshot | YES |

### Network

| Usage | Behavior | Confirm |
| --- | --- | --- |
| `wifi scan` | Local AP survey, no active probing |  |
| `wifi info` | Station status |  |
| `wifi status` | Station status |  |
| `wifi connect --ssid SSID [--pass PASS] [--ask-pass] [--save] [--hidden] [--dhcp] [--static] [--ip IP] [--gateway GATEWAY] [--subnet SUBNET] [--dns DNS]` | Join a station network, prefer --ask-pass; --save requires YES | --save only |
| `wifi disconnect` | Disconnect station | YES |
| `wifi reconnect` | Retry station credentials | YES |
| `wifi profiles list` | Current driver station profile only |  |
| `wifi forget --ssid SSID` | Clear matching station profile | YES |
| `wifi logs [--limit LIMIT]` | Recent station events, default 20 |  |
| `wifi diagnose` | Station and IPv4 checks |  |
| `wifi rssi [--interval INTERVAL] [--follow]` | One sample or follow at 200..10000 ms |  |
| `wifi channel` | Station channel |  |
| `wifi power` | TX power |  |
| `wifi country` | Regulatory domain |  |
| `wifi stats` | Station metrics |  |
| `mac show` | Local station MAC |  |
| `arp list` | Local station ARP cache |  |
| `ipconfig` | Station IPv4 configuration |  |
| `ip addr` | Station address |  |
| `ip route` | Default interface and gateway |  |
| `ip gateway` | Station gateway |  |
| `ip mtu` | Station MTU |  |
| `ip stats` | Unavailable in current SDK (LWIP_STATS disabled) |  |
| `ip config --mode MODE [--ip IP] [--gateway GATEWAY] [--subnet SUBNET] [--dns DNS]` | dhcp or static | YES |
| `dhcp status` | Station DHCP client |  |
| `dhcp renew` | Restart DHCP client | YES |
| `dns lookup --host HOST` | Resolve one host |  |
| `nslookup --host HOST` | Resolve one host |  |
| `dns status` | Configured resolvers |  |
| `dns set --primary PRIMARY [--secondary SECONDARY]` | Set IPv4 resolvers | YES |
| `ping --host HOST [--count COUNT]` | 1..10 ICMP echoes, default 4 |  |
| `tcp stats` | Unavailable in current SDK (LWIP_STATS disabled) |  |
| `udp stats` | Unavailable in current SDK (LWIP_STATS disabled) |  |
| `socket list` | Recovery-owned sockets |  |
| `socket info --id ID` | Recovery-owned sockets only |  |
| `socket close --id ID` | Recovery-owned sockets only | YES |
| `netstat` | Recovery-owned sockets |  |
| `net driver info` | Station driver and SDK |  |
| `net stack info` | lwIP version |  |
| `net stack stats` | Unavailable in current SDK (LWIP_STATS disabled) |  |
| `net stack mem` | Unavailable in current SDK (LWIP_STATS disabled) |  |
| `net events [--limit LIMIT] [--follow]` | Recent network events or follow |  |
| `net diagnose` | Station and IPv4 checks |  |
| `net reset` | Disconnect and restart station radio | YES |
| `ntp status` | Clock and SNTP state |  |
| `http head --url URL` | Verified HTTPS only, requires trust bundle |  |
| `tls info --host HOST [--port PORT] [--keep]` | Verified TLS only, default 443 |  |
