
# NovaN64-Nintendo-64-emulator-from-C++
NovaN64 Nintendo 64 emulator from C++
# NovaN64

Nintendo 64 emulator core, C++20. Covers the R4300i CPU (with real
exception handling), memory bus with TLB and PI DMA, an RSP with a
working scalar core and a partial vector unit, and a real RDP that
draws filled rectangles and flat-shaded triangles into RDRAM. No
RSP/RDP were reused from any other project or reference - everything
here was written and independently tested in this environment.

## What works (compiled and tested with g++ in this environment)

### CPU (R4300i)
- MIPS III core, 64-bit GPRs (the real architectural difference from
  Allegrex/PSP's 32-bit registers): full integer instruction set with
  correct 32-bit sign-extension semantics, true 64-bit ops
  (DADD/DADDU/DSUB/DADDI/DADDIU/DMULT/DDIV/DSLL/DSRL/DSRA plus the
  DSLL32/DSRL32/DSRA32 wide-shift variants), MULT/MULTU/DIV/DIVU and
  their 64-bit counterparts, COP0 MFC0/MTC0.
- Branch-likely instructions (BEQL/BNEL/BLEZL/BGTZL/BLTZL/BGEZL/
  BLTZALL/BGEZALL) correctly nullify their delay slot when not taken -
  verified with a dedicated test proving the delay-slot instruction's
  hit count differs correctly from the loop-taken count.
- LWL/LWR/SWL/SWR/LDL/LDR/SDL/SDR (unaligned word/doubleword access):
  formulas derived and verified against a known byte pattern at every
  possible byte offset (0-3 word, 0-7 doubleword) against plain aligned
  reads.
- COP1 (FPU): real IEEE754 single/double precision - arithmetic,
  CVT/TRUNC conversions, C.cond compares, MFC1/MTC1/CFC1/CTC1,
  BC1T/BC1F (+ likely), LWC1/SWC1/LDC1/SDC1.
- TLB (32 entries, 4KB pages): TLBWI/TLBWR/TLBR/TLBP, wired into real
  memory translation for kuseg/kseg2/kseg3 - verified end to end.
- **Real exception handling**: TLB miss and integer overflow
  (ADD/ADDI/DADD/DADDI/SUB/DSUB) raise actual MIPS exceptions with
  correct EPC/Cause/Status.EXL (including the branch-delay-slot case),
  jump to the real vector (0xFFFFFFFF80000180, or the TLB-refill vector
  when appropriate), and ERET is fully implemented. Interrupts are
  checked every Step() and actually taken (not just polled) when
  Status.IE is set and an enabled MI source is pending. Verified
  end-to-end: forced overflow -> confirmed destination register untouched
  -> confirmed landing exactly on the vector -> confirmed a handler
  there ran -> confirmed ERET returned to precisely the next instruction,
  which then continued normally.

### Bus / memory
- RDRAM, SP DMEM/IMEM, cartridge ROM, HLE PIF boot (see limitations).
- ROM format auto-detection: .z64/.v64/.n64 all normalized to the same
  big-endian representation, verified against reference data for all
  three.
- **Real PI DMA**: PI_WR_LEN/PI_RD_LEN trigger actual byte-for-byte
  RDRAM<->ROM transfers, update PI_STATUS and MI interrupt flags -
  verified with a real transfer and readback.
- **Real MI_INTR_MASK format**: paired clear/set bits per interrupt
  source (SP/SI/AI/VI/PI/DP), matching real hardware - verified.

### RSP
- Real, separate 32-bit MIPS-I-like scalar interpreter (its own class,
  no 64-bit/COP0/TLB/FPU) executing from IMEM, operating on DMEM.
  Tested: hand-assembled loop, SW writes landing correctly in DMEM,
  BREAK halting as real hardware's microcode does.
- Vector unit (COP2): 32 vector registers (8x16-bit lanes), 48-bit
  accumulator, 16-bit VCO/VCC (matching real register width).
  VADD/VSUB (carry/borrow + saturation), VMULF/VMULU/VMUDL/VMUDM/VMUDH
  (multiply-accumulate family), VRCP/VRSQ (reciprocal/inverse-sqrt via
  actual floating-point math, not real hardware's 512-entry lookup
  table - see below), VAND/VOR/VXOR/VNOR, VABS, VMOV, VEQ/VNE/VLT/VGE,
  VMRG, VSAR, LWC2/SWC2, and **element/broadcast selection** (an
  instruction can broadcast a single lane of its second vector operand
  to all 8 lanes instead of pairing lane-for-lane - a real RSP feature
  that was missing before this pass). **Bit layout is a best-effort
  reconstruction from general knowledge of MIPS COP2 vector conventions
  and public technical discussion of the RSP, not verified against real
  microcode, an authoritative hardware reference, or silicon** - I don't
  have a reliable enough independent source to call specific bit
  positions confirmed fact, so treat this encoding as "plausible
  reconstruction," not "verified real hardware." Real N64 microcode
  compiled against actual RSP tooling will very likely not decode
  correctly here. Tested for internal consistency (this project's own
  encoder and decoder agree, and the arithmetic itself is correct) via
  vector load -> VADD with saturation -> vector store (byte-for-byte
  verified), VEQ+VMRG compare-and-select, broadcast-element VADD
  (added a single lane's value to every lane of the other operand,
  verified all 8 lanes), and VRCP (computed 1/4 correctly in 16.16
  fixed point) - none of this validates against real hardware behavior,
  only against this project's own expected arithmetic results.

### RDP
- Real command encoding (not custom) - 64-bit commands, ID in bits
  61-56, verified against publicly documented N64 RDP command IDs and
  field positions.
- SET_COLOR_IMAGE, SET_FILL_COLOR, FILL_RECTANGLE, SYNC_FULL: writes
  real pixels into RDRAM. Tested end-to-end with a real command list,
  verified two independent ways (direct RDRAM read, and a PPM dump
  checked separately).
- **TRIANGLE (flat-shaded)**: the real multi-word format (YL/YM/YH in
  12.2 fixed point, three edge words with X/DxDy in 16.16 fixed point,
  real left-major handling) with genuine edge-walking scan conversion.
  Verified: a real triangle command filled exactly the pixels inside
  its bounds and nothing outside.

### Tooling
- Save states covering CPU + Bus + RSP + RDP - tested with an actual
  round-trip.

## Known limitations

- **RSP vector unit still doesn't cover everything real microcode needs**:
  VCH/VCL/VCR (clipping) are missing, and the bit-layout uncertainty
  noted above means even the ops that are implemented aren't guaranteed
  to match real microcode's actual encoding. VRCP/VRSQ use ordinary
  floating-point math rather than the real hardware's 512-entry
  lookup-table approach, so results may differ from real hardware in
  the low bits even where the general approach is right. No DMA
  between DMEM/IMEM and RDRAM yet - the tests here poke IMEM/DMEM
  directly instead of via real microcode loading.
- **RDP has no texture mapping, no color combiner, no blender, no
  Z-buffer, and no shaded (gradient-color) triangles** - only flat
  single-color fills (rectangles and triangles) work.
- **VI (video interface) is still an empty stub** - nothing scans
  RDRAM out to a continuous displayable output; testing here reads
  pixels directly and dumps them to PPM manually.
- **No SDL2/OpenGL/GLFW development headers in this sandbox** (only
  runtime libraries, no network to install dev packages) - an actual
  window/live display couldn't be written and verified here.
- **FPU exception/rounding-mode handling is not modeled** - uses the
  host's default IEEE754 behavior, not FCR31's rounding-mode bits or
  exception traps.
- **TLB is simplified**: only fixed 4KB pages (PageMask's larger sizes
  are stored but ignored); Random register behavior for TLBWR is
  approximated (modulo, not the real hardware LFSR-driven decrement).
- **Interrupt handling covers the common case, not every edge case** -
  real MIPS has more subtlety around simultaneous exceptions and
  priority ordering than is modeled here.
- **SYSCALL/BREAK throw** - no libultra (N64's OS) HLE layer, analogous
  to the syscall HLE built for the PSP project.
- **HLE PIF boot, not real PIF firmware.** Copies the first 4KB of ROM
  into SP DMEM and starts at the standard `0xA4000040` entry point,
  mirroring what real PIF boot ROM does functionally - deliberately
  avoiding needing Nintendo's copyrighted PIF boot ROM. **PC starts at
  `0xA4000040`, not the real cold-boot address `0xBFC00000`** - real
  hardware executes PIF boot ROM first (validates the CIC chip, then
  DMAs the cart and jumps to `0xA4000040`); this skips needing to
  emulate that PIF code, at the cost of not being a bit-exact cold boot.
- **No Windows .exe** - no `mingw-w64` cross-compiler or network access
  in this sandbox to get one.
- Given what's left (full RSP vector coverage, real RDP texturing/
  shading, VI output, a real window/GPU backend), this is a real, tested
  CPU+RCP foundation, not a step away from playing actual N64 games.

## Build

```
make
make demo   # branch-likely nullification + 64-bit arithmetic smoke test
./NovaN64 rom.z64
```
