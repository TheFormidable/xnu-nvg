"""Offline Blackwell CA6F release packet; no mappings, writes or submission."""
ARENA=0x60000
COMMAND=0x40000
SEMAPHORE=0x50000
PAYLOAD=0x13579bdf

def build_release(base,size):
    # Conservative 40-bit GPFIFO address range; one 32-bit semaphore in arena.
    if base<0 or base&4095 or size<ARENA or base+ARENA>1<<40:
        raise ValueError('arena outside supported GPFIFO range')
    cmd,sem=base+COMMAND,base+SEMAPHORE
    # C46F DMA incrementing method header; CA6F methods 0x5c..0x6c.
    words=(0x20000000 | (5<<16) | (0x5c>>2),
           sem&0xffffffff,sem>>32,PAYLOAD,0,1)
    entry=(cmd&0xffffffff,(cmd>>32)|(len(words)<<10))
    assert COMMAND+len(words)*4<=SEMAPHORE
    return words,entry

def self_test():
    p,e=build_release(0x200000000,ARENA)
    assert p==(0x20050017,0x50000,2,PAYLOAD,0,1)
    assert e==(0x40000,0x1802)
    for base,size in ((1,ARENA),(1<<40,ARENA),(0x200000000,4096)):
        try:build_release(base,size)
        except ValueError:pass
        else:raise AssertionError('invalid arena accepted')
    print('BLACKWELL_PACKET_FIXTURE PASS: fixed release packet and GPFIFO entry; offline only')

if __name__=='__main__':self_test()
