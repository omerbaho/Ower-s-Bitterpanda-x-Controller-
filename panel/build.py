import base64,gzip,re,subprocess,sys,os,zlib
from fontTools.ttLib import TTFont
here=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,here); import cats
F=here+'/f/package/files/'
def fonts(page):
    left=set(map(ord,re.sub(r'(?s)<style>.*?</style>|<symbol.*?</symbol>','',page)))|set(range(0x20,0x7f)); css=''
    for part in('latin','latin-ext'):
        src=F+f'overpass-{part}-wght-normal.woff2'
        have=set(TTFont(src).getBestCmap())&left; left-=have
        if not have: continue
        out=f'/tmp/{part}.woff2'
        subprocess.run([sys.executable,'-m','fontTools.subset',src,'--unicodes='+','.join('%X'%c for c in have),'--flavor=woff2','--layout-features=kern,liga','--output-file='+out],check=True)
        d=open(out,'rb').read()
        rng=','.join('U+%X'%c for c in sorted(have)) if part!='latin' else 'U+20-7E,'+','.join('U+%X'%c for c in sorted(have) if c>0x7e)
        css+='@font-face{font-family:Overpass;font-weight:100 900;font-display:block;src:url(data:font/woff2;base64,%s) format("woff2");unicode-range:%s}\n'%(base64.b64encode(d).decode(),rng)
    print('not in font:',[chr(c) for c in left if c>31]); return css
def array(name,z): return f'static const unsigned char {name}[] = {{\n'+''.join('    '+','.join(str(b) for b in z[i:i+24])+',\n' for i in range(0,len(z),24))+'};\n'
h='/* Made from the pages, cats.py and icon0.png by panel/build.py: the pages, gzipped,\n * and the tile\'s icon. The pages embed a part of the Overpass typeface, SIL Open\n * Font License 1.1. */\n'
for f,name,names in(('page.html','web_page',None),('start.html','web_start',('look','sleep')),('play.html','web_play',('look','paw'))):
    page=open(here+'/'+f,encoding='utf8').read()
    page=page.replace('<!--CATS-->',cats.symbols()).replace('<!--CATS2-->',cats.symbols(names))
    page=page.replace('/*FONT*/',fonts(page))
    open(here+'/built_'+f,'w',encoding='utf8').write(page)
    z=gzip.compress(page.encode(),9,mtime=0); print(f,len(page),'gzip',len(z)); h+=array(name,z)
    if name=='web_start': h+='#define WEB_START_SUM "%08x"\n'%zlib.crc32(page.encode())
open(sys.argv[1],'w').write(h)
if len(sys.argv)>2: open(sys.argv[2],'w').write('/* panel/icon0.png, the picture of the tile in Media. */\n'+array('tile_icon',open(here+'/icon0.png','rb').read()))
