from pathlib import Path
import sys
sys.path.insert(0,'compat')
import cardhud,placed,pilot
out=['#pragma once','#include <array>','#include <vector>','namespace wp {','using Mask=std::array<unsigned long long,6>;','struct Glyph {char c;Mask bits;};']
def mask(n):return '{'+','.join(hex((n>>(64*i))&((1<<64)-1))+'ULL' for i in range(6))+'}'
out.append('inline const Glyph digits[]={')
for k,vs in cardhud.CHARS.items():
 for v in vs:out.append("{'"+k+"',"+mask(v)+"},")
out.append('};')
out.append('inline constexpr Mask placedLabel='+mask(placed.LABEL)+';')
import re
for name,val in re.findall(r'^\s+(WIN|LOSS|AGAIN)=(0x[0-9a-f]+)',Path('compat/winpilot.py').read_text(),re.M):
 out.append('inline constexpr Mask banner'+name+'='+mask(int(val,16))+';')
out.append("struct SmallGlyph{int digit,width;unsigned bits;};")
out.append("inline constexpr SmallGlyph prices[]={")
for c in '0123456789':
 forms=(('0110','1001','1001','1001','0110'),) if c=='0' else (pilot.LEVEL_FONT[c],)+pilot._EXTRA_LEVEL_FONT.get(c,())
 for g in forms:
  out.append("{"+str(c)+","+str(len(g[0]))+","+hex(int(''.join(g)[::-1],2))+"u},")
out.append('};')
out.append('}')
Path('digits.hpp').write_text('\n'.join(out)+'\n')
