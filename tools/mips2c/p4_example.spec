# An example spec for tools/mips2c_ee.py on Persona 4 (SLUS_217.82): one function of each shape the translator has a rule for. Run it with
#   python tools/mips2c_ee.py --elf SLUS_217.82 --spec tools/mips2c/p4_example.spec --out-dir <dir> --decomp decomp --symbols decomp/config/symbol_addrs.txt
# and look at <dir>/<addr8>.c; nothing here is claimed in overrides/CLAIMS.md or compiled into the port.
# (tests/mips2c_ee_test.py translates it, and compiles the result for x86_64 and i386, when P4PC_ELF names the retail executable.)

gp 0x007690f0                      # the retail $gp (engine/include/p4pc/gmem.h P4_GP_VALUE): written into every function as a constant
code 0x00100000 0x0052da00         # retail code: a constant in these ranges that is a function start is a function pointer, not a number
code 0x0070c850 0x0070e140

func 00432f50                      # calls a function with its own a0 untouched: `pass-through parameters` in the log, a0 is a parameter of this function
func 00431b58                      # (its callees are translated too: the translator learns their parameters from the functions it translates, or from `sig` lines)
func 00432e18
func 0044b6c0                      # a float function: f12 in, f0 out (a bit trick on the argument)
func 004c7f30                      # a tail-call thunk (`j target` between the frame save and restore): a naked jump that forwards every argument

func 00399bf0                      # a `jr` jump table: seven entries at 0x00752c60
jt 00399c68 00752c60 7

func 004d3c60                      # calls the function pointer held in a data word, with no argument
icall 004d3c74 i -                 # the jalr's result is an int

# More directives (docstring of tools/mips2c_ee.py): `func <addr> name=<c name> ret=i|f|v args=<letters> end=<addr> unmarked=1`,
# `sig <callee addr> <ret> <letters|->` for a callee the translator infers wrongly, `ram <lo> <hi>`.
