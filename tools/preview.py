from pathlib import Path
from PIL import Image
base=Path(__file__).resolve().parents[1]/'build'
canvas=Image.new('RGB',(560,170*8+7*8),'#344551')
for i in range(8):
    data=(base/f'ui{i}.bgra').read_bytes()
    im=Image.frombytes('RGB',(560,170),data,'raw','BGRX')
    canvas.paste(im,(0,i*178))
canvas.save(base/'layout.png')
