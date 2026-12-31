"""Compile just the glyphs used by the fixed-size UI. No runtime font dependency."""
from pathlib import Path
import os, re
from PIL import Image, ImageFont, ImageDraw

base = Path(__file__).resolve().parents[1]
out = base/'build'
fontpath = os.environ.get('PEN_FONT',r'C:\Windows\Fonts\NotoSansSC-VF.ttf')
chars = re.sub(r'[^\u4e00-\u9fff]', '', (base/'native'/'screen.c').read_text('utf8'))
latin = ''.join(chr(i) for i in range(32,127))+'°·×'
panel_chars = '温度功耗外接'
def table(name, sizes):
    data, records = bytearray(), []
    for size, weight in sizes:
        f=ImageFont.truetype(fontpath,size)
        f.set_variation_by_axes([weight])
        codes=set(latin+ (chars if size<=16 and name=='screen' else '')+ (panel_chars if size==12 else ''))
        if size>=24: codes=set('0123456789-.')
        for ch in sorted(codes):
            m, (dx,dy) = f.getmask2(ch, mode='L',anchor='ls')
            width, height=m.size
            records.append((size*65536+ord(ch),len(data),width,height,dx,dy,round(f.getlength(ch))))
            data.extend(bytes(m))
    with (out/f'{name}_font.h').open('w',encoding='ascii') as h:
        h.write('static const Glyph glyphs[] = {\n')
        for r in records:
            h.write('{'+','.join(map(str,r))+'},\n')
        h.write('};\nstatic const unsigned char glyph_data[]={\n')
        for i in range(0,len(data),50):
            h.write(','.join(map(str,data[i:i+50]))+',\n')
        h.write('};\n')
table('screen',[(12,500),(14,560),(16,630),(18,660),(28,670)])
table('panel',[(12,500),(14,560)])
# The launcher mark is the same pulse trace as the one drawn in the header.
s=4
icon=Image.new('RGBA',(150*s,150*s),(0,0,0,0))
d=ImageDraw.Draw(icon)
def rect(box,r,fill):
    d.rounded_rectangle(tuple(int(i*s) for i in box),r*s,fill=fill)
rect((0,0,149,149),38,'#10202e')
rect((3,3,146,146),35,'#112937')
for x,h in ((29,16),(46,30),(63,54),(80,76),(97,40),(114,26)):
    rect((x-4,112-h,x+4,112),4,'#204854')
pts=[(21,81),(44,81),(58,45),(76,105),(92,65),(101,81),(128,81)]
d.line([(x*s,y*s) for x,y in pts],fill='#54f1c0',width=10*s,joint='curve')
for x,y in pts:
    d.ellipse(((x-5)*s,(y-5)*s,(x+5)*s,(y+5)*s),fill='#54f1c0')
d.ellipse((119*s,72*s,137*s,90*s),fill='#eefefa')
icon.resize((150,150),Image.Resampling.LANCZOS).save(base/'ui'/'app_icon.png',optimize=True)
