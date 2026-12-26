#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""clean_room_similarity.py BASE,... ORIGINAL,... NEW,...

NVGA A8: measures how much of the new code's token sequence also appears in the original (comments dropped). For each
NEW file: share of k-grams found in ORIGINAL, raw (k=8) and with names, numbers and strings normalised (k=16, k=24);
then the identifiers longer than 5 characters shared with ORIGINAL that the BASE files (SDK, generated family header,
NVGA's own headers) do not already explain. Needs pygments. Reads the original only to measure; prints no code of it.
"""
import sys,glob,os,re
from pygments.lexers import CppLexer
from pygments.token import Comment,Name,Literal,String,Text,Whitespace,Keyword,Operator,Punctuation
lx=CppLexer()
def toks(path, norm):
    out=[]
    for t,v in lx.get_tokens(open(path,errors='replace').read()):
        if t in Comment or t in Comment.Preproc and False: continue
        if t in Text or t in Whitespace or not v.strip(): continue
        if t in Comment: continue
        if norm:
            if t in Name: v='I'
            elif t in Literal.Number: v='N'
            elif t in String: v='S'
        out.append(v)
    return out
def grams(ts,k): return {hash(tuple(ts[i:i+k])) for i in range(len(ts)-k+1)}
def idents(path):
    return {v for t,v in lx.get_tokens(open(path,errors='replace').read()) if t in Name and len(v)>5}
orig=[f for f in sys.argv[2].split(',')]
new=[f for f in sys.argv[3].split(',')]
for norm,k in ((False,8),(True,16),(True,24)):
    og=set()
    for f in orig: og|=grams(toks(f,norm),k)
    for f in new:
        g=grams(toks(f,norm),k)
        if not g: continue
        print(f"{'norm' if norm else 'raw '} k={k:2d} {os.path.basename(f):28s} {len(g & og):5d}/{len(g):5d} = {100*len(g&og)/len(g):5.1f}%")
oi=set();[oi.update(idents(f)) for f in orig]
base=set();[base.update(idents(f)) for f in sys.argv[1].split(',') if f]
for f in new:
    shared=sorted((idents(f)&oi)-base)
    print("ident-compartidos-no-base", os.path.basename(f), len(shared), shared[:40])
