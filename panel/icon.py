# The tile's picture: the pair of the panel, drawn, on its yellow, 512 x 512.
import os,sys
here=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,here); import cats
from playwright.sync_api import sync_playwright
from PIL import Image
paw=lambda x,y,s,r:f'<g transform="translate({x} {y}) rotate({r}) scale({s}) translate(-60 -66)" fill="#f4b01e">{cats.cats["print"]}</g>'
# he sits a little further out than in the panel, so that the bow tie shows
pair=cats.cats['duo'].replace('translate(41 -3) scale(.66)','translate(46 -2) scale(.67)').replace('translate(1 33) scale(.75)','translate(-3 34) scale(.75)')
assert pair!=cats.cats['duo']
svg=('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="1024" height="1024"><rect width="512" height="512" fill="#ffc22e"/>'
     +paw(98,92,.82,-20)+paw(438,392,.74,16)+paw(356,462,.46,-14)
     +f'<g transform="translate(29 32) scale(3.8)">{pair}</g></svg>')
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--no-sandbox']); g=b.new_page(viewport={'width':1024,'height':1024}); g.set_content('<body style="margin:0">'+svg); g.screenshot(path='/tmp/icon_big.png'); b.close()
i=Image.open('/tmp/icon_big.png').convert('RGB').resize((512,512),Image.LANCZOS); i.save(here+'/icon0.png',optimize=True)
s=Image.new('RGB',(720,512),(28,30,38)); s.paste(i,(0,0)); s.paste(i.resize((160,160),Image.LANCZOS),(536,24)); s.paste(i.resize((80,80),Image.LANCZOS),(536,210)); s.save('/tmp/icon_prev.png'); print(i.size,i.mode,os.path.getsize(here+'/icon0.png'))
