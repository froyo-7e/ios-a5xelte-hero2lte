# Handoff (2026-12-30), branch `metal-port`

Goal: daily-drivable iOS 16.7.16 on a Galaxy S7 edge (hero2lte). The owner's phone is an SM-G935S (Korean, Exynos 8890).
Read `AGENTS.md`, `HEROLTE_PROGRESS.md` and `docs/herolte-howto.md` first.

## Layout
- `xnu/patches/` apply in order to pristine xnu-8796.141.3 in CI. Add a new number; do not rewrite old ones.
- `gpu/` Mesa/EAGL/audio/Metal userland, built by the `mesa-ios` workflow.
- Kernel build: `gh workflow run xnu.yml --ref metal-port -f runner=macos-26-intel` (over an hour).

## State
Patches go up to 0427. Run 52744856323 builds it: check the result first.
The patches from this week have NOT been run on a phone. The phone is free around 2027-01-14.
- 0422-0424, 0427 fast charge and battery ADC temperature (`docs/fast-charge.md`)
- 0423 charging LED, 0425 power off, 0426 Wi-Fi signal refresh
- Metal (`herometal=1`, `docs/metal-test.md`), never run on iOS 16
- Touch at normal power-on: `herotouch=3` (`docs/herolte-howto.md`)
- Owner saw apps load only sometimes (black or white screen) on an install; cause unknown, needs a log.

## Next
Bluetooth: port from wardevsa/ios-a5xelte, branch `herolte`, `xnu/patches/0342-notefe-merge.patch`, on a new branch.
After that, the front camera (`gpu/camera/` there).

## Rules
- XNU may write only BOOT. Never write EFS, RECOVERY or bootloader partitions.
- Ask the owner before any other partition write.
- Do not guess hardware register addresses. New hardware behaviour is off by default behind a boot-arg.
- Keep the boot line under 608 characters.
- Never commit device dumps, serials, passwords or Apple files.
- Do not call anything working until it has been tested on the phone.
