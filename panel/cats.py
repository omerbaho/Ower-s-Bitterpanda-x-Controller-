# The two cats, drawn after the user's own: a black and white Scottish Fold with
# a tartan bow tie, and a calico. Each sticker is a <symbol> of 120 x 120.
K='#26252b'; K2='#3b3942'; W='#fffdf9'; Y='#9ed06a'; P='#f3a3a0'; O='#ea9a4e'; O2='#c97a35'; BR='#8a5a36'; G='#b9cf9a'; INK='#26252b'

def eye(x,y,rx,ry,col,px=0,py=0,prx=3.4,pry=6.4):
    return (f'<ellipse cx="{x}" cy="{y}" rx="{rx}" ry="{ry}" fill="{col}"/><ellipse cx="{x+px}" cy="{y+py}" rx="{prx}" ry="{pry}" fill="#17161b"/>'
            f'<circle cx="{x+px-1.7}" cy="{y+py-3}" r="1.9" fill="#fff"/>')
def line(d,c,w=2.6): return f'<path d="{d}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>'
def border(*d,w=9): return ''.join(f'<path d="{x}" fill="#fff" stroke="#fff" stroke-width="{w}" stroke-linejoin="round"/>' for x in d)

# --- the Fold: a round head, the ears folded forward
FH='M60 20C86 20 102 36 102 59C102 83 84 96 60 96C36 96 18 83 18 59C18 36 34 20 60 20Z'
FL='M20 41C16 27 20 18 27 15C37 15 47 19 52 25C45 34 33 41 20 41Z'
FR='M100 41C104 27 100 18 93 15C83 15 73 19 68 25C75 34 87 41 100 41Z'
BL='M55 99L31 89Q26 88 26 94L27 112Q28 117 33 115L55 106Z'; BR_='M65 99L89 89Q94 88 94 94L93 112Q92 117 87 115L65 106Z'
def bow():
    s=''
    for d,x in((BL,0),(BR_,1)):
        s+=f'<path d="{d}" fill="#d9626b"/>'
    s+='<path d="M36 91.200V113.800M84 91.200V113.800" stroke="#33323a" stroke-width="5"/><path d="M45 95V110M75 95V110M29 102H54M66 102H91" stroke="#f3d9d3" stroke-width="2.200" opacity=".85"/>'
    return s+'<rect x="53" y="95.500" width="14" height="14" rx="4.500" fill="#b9434f"/>'
def fold(eyes,mouth,extra='',tie=True):
    muzzle='<path d="M60 44C62 54 66 60 76 65C87 70 86 84 76 91Q68 96 60 96Q52 96 44 91C34 84 33 70 44 65C54 60 58 54 60 44Z" fill="'+W+'"/>'
    ears=f'<path d="{FL}" fill="{K2}"/><path d="{FR}" fill="{K2}"/>'+line('M23 38C33 38 43 33 49 26M97 38C87 38 77 33 71 26','#57545f',2)
    nose='<path d="M55.500 68.500Q60 66.500 64.500 68.500Q63.500 73 60 74Q56.500 73 55.500 68.500Z" fill="#3a2a2e"/>'
    wh=line('M30 74L14 71M30 79L15 82M90 74L106 71M90 79L105 82','#b9b6c0',1.6)
    return border(FH,FL,FR,*((BL,BR_,'M54 96H66V108H54Z') if tie else ()))+(bow() if tie else '')+f'<path d="{FH}" fill="{K}"/>'+ears+muzzle+wh+eyes+nose+mouth+extra

# --- the calico: tall ears with dark tips
CH='M60 26C88 26 104 42 104 66C104 90 86 104 60 104C34 104 16 90 16 66C16 42 32 26 60 26Z'
CL='M20 56C17 36 20 18 26 9C36 14 47 23 54 33Z'; CR='M100 56C103 36 100 18 94 9C84 14 73 23 66 33Z'
def calico(eyes,mouth,extra='',more=(),under=''):
    ears=f'<path d="{CL}" fill="{BR}"/><path d="{CR}" fill="{O}"/><path d="M26 44C25 32 26 24 29 19C35 24 41 29 45 35Z" fill="{P}"/><path d="M94 44C95 32 94 24 91 19C85 24 79 29 75 35Z" fill="{P}"/><path d="M26 9L22.300 23L35 16Z" fill="{INK}"/>'
    face=(f'<path d="{CH}" fill="{O}"/><path d="M19 52C24 38 38 28 53 26.400C50 40 47 52 43 62C36 70 26 74 17 74C15.600 66 16.400 58 19 52Z" fill="{O2}"/>'
          f'<path d="M30 40Q36 44 37 51M41 32Q46 37 46 44" fill="none" stroke="{BR}" stroke-width="3" stroke-linecap="round"/>'
          f'<path d="M83 34Q79 39 79 45M93 43Q87 46 85 51" fill="none" stroke="{O2}" stroke-width="3" stroke-linecap="round"/>'
          f'<path d="M57 26C54 44 50 58 38 68C28 74 21 76 16.500 78C21 97 39 106 60 106C81 106 97 97 103 81C94 76 84 74 78 68C70 58 66 44 65.500 26.300Z" fill="{W}"/>')
    nose=f'<path d="M54.500 75Q60 72.500 65.500 75Q64 80 60 81.500Q56 80 54.500 75Z" fill="#ee8f8f"/>'
    wh=line('M30 82L12 80M31 88L14 92M90 82L108 80M89 88L106 92','#cfc6bd',1.6)
    return border(CL,CR,CH,*more)+under+ears+face+wh+eyes+nose+mouth+extra

fm=line('M60 74V78M60 78Q56.500 82.500 52 80M60 78Q63.500 82.500 68 80','#3a2a2e',2.2)
cm=line('M60 81.500V85M60 85Q55.500 90 50.500 87M60 85Q64.500 90 69.500 87','#8a5a4c',2.2)

PAW='M0-22C10-22 17-15 17-5C17 2 15 7 14 13V34H-14V13C-15 7-17 2-17-5C-17-15-10-22 0-22Z'
TOES=''.join(f'<ellipse cx="{x}" cy="{y}" rx="{a}" ry="{b}" fill="{P}" transform="rotate({r} {x} {y})"/>' for x,y,a,b,r in((-10.5,-6,3.1,4.2,-22),(-3.8,-13,3.2,4.4,-6),(3.8,-13,3.2,4.4,6),(10.5,-6,3.1,4.2,22)))+f'<path d="M0-5C5.500-5 9 0 8.500 4C8 8 4 7.500 0 7.500C-4 7.500-8 8-8.500 4C-9-0-5.500-5 0-5Z" fill="{P}"/>'
def paw(tf): return f'<g transform="{tf}"><path d="{PAW}" fill="#fff" stroke="#fff" stroke-width="9" stroke-linejoin="round"/><path d="{PAW}" fill="{W}"/><path d="M-14 17H14V34H-14Z" fill="{O}"/>{TOES}</g>'+'' 

cats={
# waiting for a controller: he looks up at the finger
'wait':fold(eye(41,55,9.5,9.5,Y,1.5,-3,4.2,6)+eye(79,55,9.5,9.5,Y,-1.5,-3,4.2,6),fm),
# something is happening: she watches closely
'look':calico(eye(39,62,9.5,10,G,1,1,6.4,7.6)+eye(81,62,9.5,10,G,-1,1,6.4,7.6),cm),
# connected: a high five
'paw':calico(line('M30 64Q38 55 47 64M73 64Q82 55 90 64',INK,3.6),'<path d="M52 85Q60 99 68 85Q60 88 52 85Z" fill="#d9626b"/>'+line('M60 81.500V85M60 85Q55 89 50 85.500M60 85Q65 89 70 85.500','#8a5a4c',2.2),paw('translate(101 86) rotate(13) scale(.9)')),
# lost: the bow tie cannot hide it
'sad':fold(eye(41,58,9.5,9,Y,0,2,5.6,6.2)+eye(79,58,9.5,9,Y,0,2,5.6,6.2)
    +f'<path d="M29 53L52 44V36H28ZM91 53L68 44V36H92Z" fill="{K}"/>'+line('M31 52L50 46M89 52L70 46','#6b6874',2.6),
    line('M60 74V78M52.500 83.500Q60 76 67.500 83.500','#3a2a2e',2.4),
    '<path d="M33 67C37 73 38.500 76 38.500 79A5.500 5.500 0 0 1 27.500 79C27.500 76 29 73 33 67Z" fill="#7cc4f2" stroke="#fff" stroke-width="1.500"/>'),
# asleep: switched off, nobody there
'sleep':(lambda body,tail: border(body,'M27 74C24 60 27 51 31 46C39 49 46 54 50 61Z','M70 71C73 59 71 51 67 46C60 48 54 53 51 59Z')
    +f'<path d="{body}" fill="{O}"/><path d="M62 53C76 46 94 50 103 62C98 70 84 70 74 64Q66 59 62 53Z" fill="{K}"/><path d="M80 98C92 96 104 88 108 80C111 92 104 103 92 105Q84 106 80 98Z" fill="{O2}"/>'
    +f'<path d="M27 74C24 60 27 51 31 46C39 49 46 54 50 61Z" fill="{BR}"/><path d="M70 71C73 59 71 51 67 46C60 48 54 53 51 59Z" fill="{O}"/><path d="M31 46L29 54L37 50Z" fill="{INK}"/>'
    +f'<path d="M49 57C64 57 75 66 75 80C75 93 64 101 49 101C34 101 23 93 23 80C23 66 34 57 49 57Z" fill="{O}"/><path d="M25 73C29 63 38 58 47 57C45 67 42 75 37 80Q30 83 23.500 82Q23.400 77 25 73Z" fill="{O2}"/>'
    +f'<path d="M47 57C46 70 42 78 32 84Q28 86 25 88C30 97 38 101 49 101C60 101 69 97 73 89Q68 85 63 82C56 76 53 68 52.500 57Z" fill="{W}"/>'
    +line('M32 81Q37 86 43 81M56 81Q61 86 67 81',INK,3)+f'<path d="M46 87Q49.500 85.500 53 87Q52 90.500 49.500 91.500Q47 90.500 46 87Z" fill="#ee8f8f"/>'+line('M49.500 91.500Q46.500 95.500 43 93.500M49.500 91.500Q52.500 95.500 56 93.500','#8a5a4c',2)
    +f'<path d="{tail}" fill="none" stroke="{O2}" stroke-width="11" stroke-linecap="round"/><path d="M56 107Q63 108 70 107" fill="none" stroke="{W}" stroke-width="11" stroke-linecap="round"/>'
    +line('M84 28H97L85 41H98',"currentColor",4)+line('M104 11H113L105 20H114',"currentColor",3.2))
    ('M60 50C90 42 114 58 114 82C114 104 98 112 72 112H42C22 112 14 100 18 86C22 66 38 54 60 50Z','M104 97Q88 108 56 107'),
# all is well: both, as in the photo
'duo':'<g transform="translate(41 -3) scale(.66)">'+fold(eye(41,56,9.5,9.5,Y,0,0,3.6,7)+eye(79,56,9.5,9.5,Y,0,0,3.6,7),fm)+'</g><g transform="translate(1 33) scale(.75)">'+calico(eye(39,62,9.5,10,G,0,0,4,7.6)+eye(81,62,9.5,10,G,0,0,4,7.6),cm)+'</g>',
# a print, for the list
'print':''.join(f'<ellipse cx="{x}" cy="{y}" rx="{a}" ry="{b}" transform="rotate({r} {x} {y})"/>' for x,y,a,b,r in((23,56,11,15,-28),(45,31,12,17,-8),(75,31,12,17,8),(97,56,11,15,28)))+'<path d="M60 56C78 56 92 74 90 90C88 105 74 101 60 101C46 101 32 105 30 90C28 74 42 56 60 56Z"/>',
}
# --- both of them with what can be plugged in: 200 x 130
def he(px=0,py=0,a=4.4,b=6.8): return ''.join(eye(x,56,9.5,9.5,Y,px,py,a,b) for x in(41,79))
def she(px=0,py=0,a=5,b=7.6): return ''.join(eye(x,62,9.5,10,G,px,py,a,b) for x in(39,81))
def at(x,y,s,d,r=0): return f'<g transform="translate({x} {y})'+(f' rotate({r})' if r else '')+f' scale({s})">{d}</g>'
happy='<path d="M52 85Q60 99 68 85Q60 88 52 85Z" fill="#d9626b"/>'+line('M60 81.500V85M60 85Q55 89 50 85.500M60 85Q65 89 70 85.500','#8a5a4c',2.2)
# a paw put down on something; its arm comes from above
ARM='M-9-20H9L10 4C10 12 5 15 0 15C-5 15-10 12-10 4Z'
def rest(x,y,arm,r=0,s=1): return at(x,y,s,border(ARM,w=7)+f'<path d="{ARM}" fill="{W}"/><path d="M-9-20H9L9.600-5Q0 1-9.600-5Z" fill="{arm}"/>'+line('M-3.600 8V14M3.600 8V14','#b9aeb4',2),r)
def solid(d,c,w=8): return border(d,w=w)+f'<path d="{d}" fill="{c}"/>'
def rr(x,y,w,h,r): return f'M{x+r} {y}H{x+w-r}Q{x+w} {y} {x+w} {y+r}V{y+h-r}Q{x+w} {y+h} {x+w-r} {y+h}H{x+r}Q{x} {y+h} {x} {y+h-r}V{y+r}Q{x} {y} {x+r} {y}Z'
def phones(l,r,top,y,c,d):
    band=f'M{l} {y}C{l} {top-8} {r} {top-8} {r} {y}'
    a,b=rr(l-10,y-17,18,36,8.5),rr(r-8,y-17,18,36,8.5)
    return (f'<path d="{band}" fill="none" stroke="#fff" stroke-width="17"/>'+border(a,b,w=8)+f'<path d="{band}" fill="none" stroke="{d}" stroke-width="9"/>'+line(band,c,4.5)
        +f'<path d="{a}" fill="{c}"/><path d="{b}" fill="{c}"/>'+line(f'M{l-4} {y-8}V{y+10}M{r+4} {y-8}V{y+10}','#fff',2.6))
def note(x,y,s=1): return at(x,y,s,line('M0 0V-17L13-20V-3','currentColor',3.6)+'<ellipse cx="-4" cy="1" rx="5" ry="4" fill="currentColor"/><ellipse cx="9" cy="-2" rx="5" ry="4" fill="currentColor"/>')
def keys(x,y,w,rows):
    s=''
    for j,n in enumerate(rows):
        k=(w-(n-1)*3)/n
        for i in range(n): s+=f'<rect x="{x+i*(k+3):.1f}" y="{y+j*9}" width="{k:.1f}" height="6.500" rx="1.800" fill="'+('#ffc22e' if (j,i) in((0,2),(1,1),(1,2),(1,3)) else '#eef2f4')+'"/>'
    return s
MOUSE='M0-25C12-25 17-16 17-3V8C17 20 10 27 0 27C-10 27-17 20-17 8V-3C-17-16-12-25 0-25Z'
def wheel(x,y,r,s=1):
    return at(x,y,s,f'<circle r="39" fill="none" stroke="#fff" stroke-width="18"/><path d="M-36 0H36M0 0V36" stroke="#fff" stroke-width="22"/>'
      +f'<path d="M-36 0H36M0 0V36" stroke="#56616b" stroke-width="12"/><circle r="39" fill="none" stroke="#23272e" stroke-width="10.500"/><path d="M-6.700-38.400A39 39 0 0 1 6.700-38.400" fill="none" stroke="#ffc22e" stroke-width="10.500"/>'
      +f'<circle r="14" fill="#23272e"/><g fill="#f4b01e" transform="translate(-9 -9.500) scale(.15)">'+PRINT+'</g>'
      +'<circle cx="-23" cy="0" r="3" fill="#e0574c"/><circle cx="23" cy="0" r="3" fill="#62b6e8"/>',r)
PRINT=''.join(f'<ellipse cx="{x}" cy="{y}" rx="{a}" ry="{b}" transform="rotate({r} {x} {y})"/>' for x,y,a,b,r in((23,56,11,15,-28),(45,31,12,17,-8),(75,31,12,17,8),(97,56,11,15,28)))+'<path d="M60 56C78 56 92 74 90 90C88 105 74 101 60 101C46 101 32 105 30 90C28 74 42 56 60 56Z"/>'

scenes={
# headphones: both listen, each in their own way
'hp':at(2,27,.82,fold(line('M31 57Q41 66 51 57M69 57Q79 66 89 57',Y,3.8),fm)+phones(16,104,2,62,'#d9626b','#7f2f3a')+border(FL,FR,w=5)+f'<path d="{FL}" fill="{K2}"/><path d="{FR}" fill="{K2}"/>'+line('M23 38C33 38 43 33 49 26M97 38C87 38 77 33 71 26','#57545f',2),-5)
    +at(104,13,.85,calico(she(0,-1),happy)+phones(14,106,18,66,'#3f78d8','#22407a'),6)+note(95,21,.78)+note(9,30,.66),
# the keyboard: four paws on it
'kb':at(5,1,.82,fold(he(1,4),fm))+at(97,-5,.86,calico(she(-2,4),cm))
    +solid(rr(14,90,172,37,7),'#39424c')+keys(21,96,158,(13,12,11))
    +rest(38,96,K,6,.86)+rest(74,99,K,-5,.86)+rest(126,99,O,5,.86)+rest(163,96,O,-6,.86),
# the mouse: what a cat does with one
'mouse':at(1,9,.84,fold(he(3,4,6.4,7.6),line('M60 74V78M56 82Q60 79 64 82','#3a2a2e',2.4)))+at(98,1,.88,calico(she(-3,4,6.6,7.8),happy))
    +f'<path d="M101 84C100 72 91 72 93 58C94 49 101 45 99 34" fill="none" stroke="#fff" stroke-width="10" stroke-linecap="round"/>'+line('M101 84C100 72 91 72 93 58C94 49 101 45 99 34','#39424c',3.6)
    +at(101,101,1,solid(MOUSE,'#e6ebee')+'<path d="M0-25C12-25 17-16 17-3H-17C-17-16-12-25 0-25Z" fill="#c9d2d8"/>'+line('M0-25V-3M-17-3H17','#7d8993',2)+'<rect x="-3" y="-19" width="6" height="11" rx="3" fill="#ffc22e"/>')
    +rest(66,106,K,-62,.9)+rest(134,106,O,74,.9),
# the wheel, its pedals and the lever
'wheel':at(18,-10,.84,fold(he(2,2),fm))+at(104,-6,.84,calico(she(-3,3),happy))
    +solid(rr(139,112,54,15,5),'#39424c')+''.join(solid(rr(x,92,12,26,3.5),c,5)+line(f'M{x+3.5} 99H{x+8.5}M{x+3.5} 105H{x+8.5}','#39424c',2) for x,c in((144,'#c9d2d8'),(160,'#c9d2d8'),(176,'#ffc22e')))
    +wheel(68,94,-14,.78)+rest(36,90,K,20,.8)+rest(99,84,K,-24,.8)+rest(150,88,O,0,.84),
}
SIZE={k:(200,130) for k in scenes}; cats.update(scenes)
import re
def symbols(names=None):
    s=''.join(f'<symbol id="c-{k}" viewBox="0 0 {SIZE.get(k,(120,120))[0]} {SIZE.get(k,(120,120))[1]}" overflow="visible">{v}</symbol>' for k,v in cats.items() if not names or k in names)
    return re.sub(r'(\.\d*?)0+(?=[^\d])',lambda m:m.group(1) if m.group(1)!='.' else '',s)
if __name__=='__main__':
    names=list(cats); cols=('#ffc22e','#2346e0','#0a7a4c','#bf3216','#4b5b67','#e9eef1','#1a2731')
    h='<body style="margin:0;font:0/0 a"><svg width=0 height=0 style="position:absolute">'+symbols()+'</svg>'
    for c in cols[:5]+cols[5:]: h+=f'<div style="background:{c};color:#fff;padding:8px">'+''.join(f'<svg width=150 height=150 style="margin:4px;overflow:visible;fill:{"#13212b" if c in("#ffc22e","#e9eef1") else "#fff"}"><use href="#c-{n}"/></svg>' for n in names)+'</div>'
    open('/tmp/cats.html','w').write(h); print(len(symbols()))
