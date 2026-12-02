"""Read-only candidate inventory, not proof of a runtime request or version."""
import re
from abi_support import GUEST_WRAPPED,WORKER_WRAPPED
PATTERN=re.compile(rb'(?<![A-Za-z0-9_])(?:__)?pthread_[A-Za-z0-9_]{1,96}(?=\x00)')
def candidates(images):
    known={}
    for provider,version,name in set(GUEST_WRAPPED)|set(WORKER_WRAPPED):
        if provider=='libpthread.so.0':known.setdefault(name,set()).add(version)
    result=[]
    for m in images:
        names=sorted({match.group().decode('ascii') for match in PATTERN.finditer(m.image)})
        result.append(dict(module=m.path.name,matched=len(names),
            missing=[n for n in names if n not in known],
            available={n:sorted(known[n]) for n in names if n in known}))
    return result
