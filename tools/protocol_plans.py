#!/usr/bin/env python3
"""Write the call-protocol summary and the x87 plan of the optimised build to build/call-protocol-v2/.

The shared analyses (ext/x86-recomp-lifter/tools/call_protocol.py and x87_locals.py) do the work. This adds one rule to
the first: functions that jump into the middle of another one's frame (install_pieces). The images in generated/input
already hold the change that tools/lift_postal2.py makes to them, so they are the code the C was made from.

    python tools/protocol_plans.py            # both; after every lift
    python tools/protocol_plans.py protocol   # one of them
    python tools/protocol_plans.py x87
"""
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/call-protocol-v2"
sys.path[:0] = [str(ROOT / "ext/x86-recomp-lifter/tools")]


def install_pieces(cp):
    """Teach the register analysis about pieces: bodies that another body jumps into while it still has callee-saved
    registers saved or changed.

    The analysis follows such a jump when nothing else refers to the target (a fragment). A piece that is also
    called or whose address seems to be taken is analysed as a function of its own, and then its `push ebp` of an
    argument looks like a save, and its pops of registers the first piece saved go unpublished: the caller gets a
    stale ebp. Pieces of that kind are entered and left with all four registers live."""
    original = cp.cs_pass
    pieces, unknown = set(), set()

    def cs_pass(graphs, bodies, cs_in, cs_out, helpers, fragments):
        changed = original(graphs, bodies, cs_in, cs_out, helpers, fragments)
        if changed:
            return True
        found = set()
        for name, g in graphs.items():
            tails = [(i, e[1]) for i, e in enumerate(g.exit) if e is not None and e[0] == "tail"]
            if not tails or name in helpers:
                continue
            state = None if name in pieces else cp.cs_states(g, g.entry, cs_out, helpers, bodies)
            for i, target in tails:
                if state is not None and (state[i] is None or all(s == cp.ST_E for s in state[i])):
                    continue
                if target in bodies and target not in helpers and target not in fragments:
                    found.add(target)
                elif target is None and not g.succ[i]:
                    unknown.add((name, g.insns[i].address if g.insns[i] else 0))
        new = found - pieces
        pieces.update(new)
        for name in new:
            cs_in[name] = cs_out[name] = cp.CS
        print(f"pieces: {len(pieces)}, {len(new)} new; {len(unknown)} jumps to unknown places with registers changed",
              flush=True)
        if not new:
            (OUT / "pieces.json").write_text(json.dumps(
                {"pieces": sorted(pieces), "unknown": sorted([n, f"{a:08X}"] for n, a in unknown)}, indent=1) + "\n")
        return bool(new)

    cp.cs_pass = cs_pass


def analyse(step):
    os.environ["PORT_GAME_ROOT"] = str(ROOT)
    import call_protocol as cp
    if step == "protocol":
        install_pieces(cp)
        sys.argv[1:] = ["--out", str(OUT / "summary.json")]
        cp.main()
    else:
        import x87_locals
        x87_locals.analyse(OUT / "x87-v3.json")


def main():
    steps = sys.argv[1:] or ["protocol", "x87"]
    if set(steps) - {"protocol", "x87"}:
        raise SystemExit(__doc__)
    OUT.mkdir(parents=True, exist_ok=True)
    if len(steps) == 1:
        return analyse(steps[0])
    for step in steps:   # a process each: the first one's memory is needed by the second
        subprocess.run([sys.executable, __file__, step], check=True)


if __name__ == "__main__":
    main()
