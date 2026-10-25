"""Generate only the 16x16 Chinese glyphs used in OLED literal strings."""
from pathlib import Path
import re
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'App/Menu.c').read_text(encoding='utf-8-sig')
strings=re.findall(r'"((?:[^"\\]|\\.)*)"',source)
chars=sorted(set(''.join(strings)))
chars=[c for c in chars if '\u4e00'<=c<='\u9fff']
font=ImageFont.truetype('C:/Windows/Fonts/simsun.ttc',16)
entries=[]
preview=Image.new('RGB',(16*12*3,16*((len(chars)+11)//12)*3),'white')
for i,c in enumerate(chars):
    glyph=Image.new('L',(16,16)); draw=ImageDraw.Draw(glyph)
    draw.text((0,0),c,font=font,fill=255)
    values=[sum((1<<bit) for bit in range(8) if glyph.getpixel((x,page*8+bit))>=100) for page in range(2) for x in range(16)]
    index='0x%04X'%ord(c)
    entries.append('    {'+index+', {'+','.join('0x%02X'%v for v in values)+'}}, /* '+c+' */')
    preview.paste(glyph.resize((48,48),Image.Resampling.NEAREST).convert('RGB'),((i%12)*48,(i//12)*48))
entries.append('    {0, {0xFF,0x01,0x01,0xF1,0x09,0x09,0xE9,0xA9,0xF1,0x01,0x01,0x01,0x01,0x01,0x01,0xFF,0xFF,0x80,0x80,0x80,0x80,0x80,0x8D,0x8D,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0xFF}}')
path=ROOT/'BSP/oled_data.c'
text=path.read_text(encoding='utf-8-sig')
replacement='const ChineseCell_t OLED_CF16x16[] =\n{\n'+'\n'.join(entries)+'\n};'
text,count=re.subn(r'const ChineseCell_t OLED_CF16x16\[\]\s*=\s*\{.*?\n\};',lambda m:replacement,text,flags=re.S)
if count!=1: raise RuntimeError('Chinese font table was not found exactly once')
path.write_text(text,encoding='utf-8')
dest=ROOT/'Output/QA';dest.mkdir(parents=True,exist_ok=True)
preview.save(dest/'chinese-glyphs.png')
(dest/'chinese-glyphs.txt').write_text(''.join(chars),encoding='utf-8')
print('Chinese glyphs:',len(chars),'ROM bytes:',(len(chars)+1)*34)
