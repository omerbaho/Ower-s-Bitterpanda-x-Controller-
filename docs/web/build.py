# The web page: python3 docs/web/build.py writes index.html and en.html. Pictures: docs/img/web.
import json,os,sys
from html import escape
R=os.path.abspath(os.path.dirname(__file__)+'/../..'); sys.path.insert(0,R+'/panel'); sys.dont_write_bytecode=True; import cats
G='https://github.com/omerbaho/Ower-s-Bitterpanda-x-Controller-'; U='https://omerbaho.github.io/Ower-s-Bitterpanda-x-Controller-/'
ELF=G+'/raw/main/dist/Owers-Bitterpanda-x-controller.elf'
import os
ROOT=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# The download link never changes; the file behind it is always the newest version
# in versions/. Its number on the page comes from there too.
import glob as _g,re as _r,shutil as _s
_V={int(_r.search(r'panel(\d+)\.elf$',f).group(1)):f for f in _g.glob(os.path.join(ROOT,'versions/panel*/*.elf')) if _r.search(r'panel\d+\.elf$',f)}
NEW=max(_V)
_top=max(int(_r.search(r'panel(\d+)$',d).group(1)) for d in _g.glob(os.path.join(ROOT,'versions/panel*')) if _r.search(r'panel\d+$',d))
assert NEW==_top,f'versions/panel{_top} has no ELF'
_s.copyfile(_V[NEW],os.path.join(ROOT,'dist/Owers-Bitterpanda-x-controller.elf'))
T={
'tr':dict(file='index.html',url=U,other=('README.en.html','English'),title="PS5'te Xbox kolu ve Bluetooth kulaklık kullanma",
 desc="Jailbreak'li PS5'e Xbox, Switch, PS4 ve 8BitDo kolu, Bluetooth kulaklık, klavye, mouse ve direksiyon bağlayan ücretsiz program. Resimli anlatım.",
 h1="PS5'te Xbox kolunla oyna",lead="Xbox, Switch, PS4 ve 8BitDo kolların PS5'te DualSense gibi çalışır. Bluetooth kulaklık, klavye, mouse ve direksiyon da bağlanır. Ücretsiz, ek adaptör gerekmez.",
 dl='Programı indir',gh='GitHub sayfası',need="Jailbreak'li PS5 gerekir. Son sürüm: panel%d."%NEW,
 nav=[('kurulum','Kurulum'),('kollar','Kollar'),('kulaklik','Kulaklık'),('klavye','Klavye ve mouse'),('direksiyon','Direksiyon'),('ayarlar','Ayarlar'),('bilgisayar','PC programı'),('denenen','Ne denendi?'),('sorular','Sorular')],
 setup=('Nasıl kurulur?',["<b>Programı indir.</b> Tek bir ELF dosyası.","<b>PS5'e gönder.</b> PS5'te ELF yükleyicin açık olsun. Dosyayı PS5'in IP adresine, 9021 portuna yolla. Bilgisayarda Python varsa repodaki araç yeter: <code>python3 send_payload.py PS5_IP dosya.elf</code>","<b>Paneli aç.</b> PS5'te Medya bölümündeki kedili simgeye gir ya da aynı ağdaki telefonundan <code>http://PS5_IP:8095</code> adresini aç.","<b>Cihazını bağla.</b> Aşağıdan kolunu seç ve adımları izle. Bağlanınca PS5 ekranında kullanıcını seç."],[('arama','Panel açılınca: kolunu bekliyor'),('kol','Kol bağlanınca: yeşil ekran'),('cok-kol','Birden fazla kol aynı anda')]),
 pads=('Kolun nasıl bağlanır?','Kolunu seç, ekranda göreceğin sayfa yanında dursun.',[
  ('xbox','Xbox',["Panelde <b>Xbox</b>'ı seç.","Kolun üst kenarındaki küçük eşleştirme tuşunu, ışık hızlı yanıp sönene kadar basılı tut.","Ekran yeşile dönünce kullanıcını seç."],'USB kablosuyla da çalışır, yalnızca tak.'),
  ('ds4','PS4 (DualShock 4)',["Panelde <b>DualShock 4</b>'ü seç.","<b>Share</b> ve <b>PS</b> tuşlarını, ışık çubuğu hızlı yanıp sönene kadar birlikte tut.","Ekran yeşile dönünce kullanıcını seç."],''),
  ('ds3','PS3 (DualShock 3)',["Kolu kabloyla PS5'e tak.","Ekranda “DualShock 3 tanıtıldı” yazınca kabloyu çıkar.","<b>PS</b> tuşuna bas."],'Kablo yalnızca ilk seferde gerekir, veri taşıyan bir kablo olmalı.'),
  ('pro','Switch Pro',["Panelde <b>Switch Pro</b>'yu seç.","Şarj girişinin yanındaki küçük tuşu, ışıklar sırayla yanıp sönene kadar basılı tut.","Ekran yeşile dönünce kullanıcını seç."],'Switch 2 Pro da aynı şekilde.'),
  ('joy','Joy-Con',["Panelde <b>Joy-Con</b>'u seç.","SL ve SR ile aynı kenardaki küçük yuvarlak tuşu tut.","Biri bağlanınca diğerini de eşleştir, ikisi tek kol olur."],"Joy-Con USB'den çalışmaz."),
  ('bit','8BitDo',["Kolu Switch modunda aç: arkadaki anahtarı S'ye getir ya da Y ile Start'a birlikte bas.","Eşleştirme tuşunu 3 saniye tut.","Ekran yeşile dönünce kullanıcını seç."],''),
  ('other','Başka kol',["Kolu eşleştirme moduna al. Çoğunda üstteki küçük tuş ya da Home birkaç saniye tutulur.","Işık hızlı yanıp sönünce panel kolu bulur."],'USB kablolu kollarda ve 2.4 GHz alıcılarda yalnızca takman yeterli.')]),
 hp=('Kulaklık nasıl bağlanır?','Oyunun sesi kulaklığa gider. Televizyonun sesi açık kalır, mikrofon çalışmaz.',[
  ('Bluetooth kulaklık',["Önce kolunu bağla.","Kulaklığı eşleştirme moduna al.","Panelde <b>Kulaklık ara</b>'ya bas.","“Ses kulaklıkta” yazınca hazır."],"Ses çalarken kol bağlayacaksan önce <b>DualSense'e yol ver</b>'e bas. Ses biraz geç gelir. DualSense Bluetooth'tayken titreşim sesi kesebilir, onu kabloyla kullan."),
  ('Kola takılan 3,5 mm kulaklık',["DualShock 4: kabloyla ya da Bluetooth'ta çalışır.","Xbox ve Switch 2 Pro: kolu USB kablosuyla tak.","Kulaklığı kola takınca ses kendiliğinden başlar."],"Xbox kolu Bluetooth'ta ses taşımaz."),
  ('USB kulaklık',["Önce PS5'e tak, çoğunu PS5 kendisi çalar.","Ses gelmezse panelde <b>Program çalsın</b>'ı seç."],'')],[('kulaklik-ara','Kulaklık aranıyor'),('kulaklik','Kulaklık bağlı'),('kulaklik-kol','3,5 mm ve USB seçenekleri')]),
 kb=('Klavye ve mouse nasıl kullanılır?','Açık olan oyun tanınır, PC sürümündeki tuşlar kendiliğinden yüklenir. Seti olmayan oyun benzerininkini kullanır.',[
  ('USB',["Panelde <b>Klavye ve fare</b>'yi aç.","Klavyeyi ve mouse'u PS5'e tak."],''),
  ('Bluetooth',["Cihazı eşleştirme moduna al, panelde <b>Bluetooth'ta ara</b>'ya bas.","Ekranda kod çıkarsa klavyede yaz, Enter'a bas."],"PS5'in kendi Bluetooth listesindeyse önce oradan sil."),
  ('Bilgisayarınkini kullan',["Panelde <b>Bilgisayardan kullan</b>'ı aç.","Bilgisayarda <code>http://PS5_IP:8095/play</code> adresine gir ve sayfaya tıkla."],''),
  ('Tuşları telefondan gör',["Oyunu aç, telefonundan paneli aç.","<b>Oyunun tuşları</b> kartında hangi tuş ne yapıyor yazar."],''),
  ('Tek tuşla birden çok tuş',["<b>Tek tuşla birden çok tuş</b> bölümünde örneğin L3 ve R3'ü seç.","<b>Klavye tuşunu seç</b>'e, sonra klavyede V'ye bas."],'V artık ikisine birden basar.'),
  ('GTA VI',["Panelde <b>GTA VI: 1:1 fare</b>'yi aç.","Araca binince tuşlar kendiliğinden değişir."],'Oyunun belleğine yazar. Yalnızca tek kişilik oyunda kullan, çevrimiçi oyunda hesabın yasaklanabilir.')],[('kart','Oyunun tuş kartı'),('birlesik','Tek tuşla birden çok tuş'),('klavye','Klavye ve mouse bölümü'),('kod','Bluetooth klavye kodu'),('gta','Bilgisayardan kullanma ve GTA VI'),('tuslar','Her oyunun tuşları değiştirilebilir')],('pc','Bilgisayarda açılan sayfa')),
 wh=('Direksiyon nasıl bağlanır?','Logitech, Thrustmaster, Fanatec, Moza, Hori ve başkaları. <a href="docs/DIREKSIYON.html">Model listesi</a>',[
  ('Bağla ve sür',["Panelde <b>Direksiyon</b>'u aç, direksiyonu USB ile tak.","Kolunla birlikte kullan: gaza basınca sürüşe geçer, sol çubukla yürüyünce yayaya döner."],'Oyunun kuvvet geri bildirimi gelmez.'),
  ('Pedallar yanlışsa öğret',["<b>Pedalları ve tuşları öğret</b>'e bas.","Ekranda yazan pedala bas, sırayla devam et."],'')],[('direksiyon','Açı ve pedallar canlı görünür'),('ogret','Pedalları öğretme')]),
 st=('Tuşlar ve titreşim nasıl ayarlanır?','Ayarlar kaydedilir, kol yeniden bağlanınca da geçerlidir.',[
  ('Tuş değiştir',["Panelde kolunun altındaki <b>Tuş değiştir</b>'e bas.","Solda kolunun tuşu, sağda PS5'teki karşılığı var. Sağdan seç.","Kolda bir tuşa basınca satırı sarı yanar."],''),
  ('M1, M2 ve arka tuşlar',["<b>Tuş değiştir</b>'e bas, aşağıda <b>Ek tuşlar</b>'a in.","Ek tuşa bas, satırı açılır. Yapacağı tuşları seç, örneğin üçgen ve kare.","Satırı yoksa <b>Ek tuş öğret</b>'e bas, kolu bırak, sonra ek tuşa 3 kez bas."],'Bluetooth\'ta da çalışır. Ek tuş kolda başka bir tuşu taklit ediyorsa önce kolun kendi ayarından ona iki tuş ver, örneğin Select + L3.'),
  ('Titreşim gücü',["<b>PS5 oyunlarında titreşim</b> bölümünde Hafif, Normal ya da Güçlü seç."],'Kendi titreşimi olmayan oyunlarda oyunun sesinden titreşim üretebilir.'),
  ('Kol hoparlörü (PS4 kolu)',["Panelde <b>Kol hoparlörü</b> bölümünde <b>Otomatik</b>'i seç.","<b>Deneme sesi</b> ile dene, sonra oyunu aç."],'Oyunun DualSense hoparlörüne gönderdiği sesler gelir. Astro Bot\'ta denendi. Oyunun belleğini değiştirir: çevrimiçi oynamadan önce <b>Yalnızca Astro</b>\'yu seç ve oyunu yeniden başlat, yoksa hesabın engellenebilir.')],[('tus-ayarlama','Tuş atama'),('ek-tus','Ek tuşlar: P1 = kare + üçgen'),('titresim','Titreşim ayarları')]),
 pc=('Windows için Bitterpanda PC',"DualShock 4 ve DualSense'in hoparlörünü ve tetiklerini bilgisayar oyunlarında kullanır. Windows 10 ve 11, 64 bit.","<b>Hazırlanıyor, henüz indirilemiyor.</b> Gerçek bir Windows bilgisayarında ve gerçek kolla daha denenmedi.",[
  ('Kol hoparlörü',["Panelde oyunun yanında neyin çalacağını seç: bütün ses, yalnızca konuşmalar ya da yalnızca telsiz ve telefon sesleri.","<b>Deneme sesi çal</b> ile dene."],"PC oyunları kola ayrı ses göndermez, program sesi oyunun sesinden ayıklar ve bazılarını kaçırabilir. DualSense'in hoparlörü yalnızca kabloyla çalışır."),
  ('DualSense tetikleri',["Oyun için L2 ve R2 etkisini seç.","DSX için yapılmış bir modun varsa oyunu aç, program onu dinler."],"Kabloyla ve Bluetooth ile."),
  ('Xbox kolu olarak göster',["ViGEmBus sürücüsünü kur, bilgisayarı yeniden başlat.","Panelde <b>Xbox kolu olarak göster</b> bölümünden kolunu aç.","Oyun kolu iki kez görürse HidHide'ı da kur."],"PlayStation kolları, diğer kollar, direksiyon, klavye ve mouse için. Titreşim, gyro ile nişan, tuş atama ve M1–M4 burada.")],'Bitterpanda PC paneli',f"Sürücüler <a href=\"https://github.com/nefarius/ViGEmBus\">ViGEmBus</a> ve <a href=\"https://github.com/nefarius/HidHide\">HidHide</a>, Nefarius Software Solutions'ındır. PC programı, PS5 programından farklı olarak kapalı kaynaklı olacak."),
 tested=("Ne denendi?",[("Gerçek PS5'te çalışıyor (14.42)","Xbox, Nintendo Switch, PS4 ve DualSense kolları. Xbox ve PS4'te Bluetooth titreşimi. Bluetooth kulaklık. Astro Bot'ta DualShock 4'ün hoparlörü ve kurbağa eldivenleri."),("Yalnızca simülasyonda denendi","Kablolu kulaklık, klavye, mouse, direksiyon, ek tuşlar, GTA VI kısmı ve diğer kollar."),("Desteklenmiyor","Xbox 360 kablosuz alıcısı, Xbox One kablosuz adaptörü, USB'den Joy-Con.")]),
 faq=('Sık sorulanlar',[("Jailbreak olmadan çalışır mı?","Hayır. Jailbreak'siz PS5'te Xbox kolu için ayrı bir USB dönüştürücü gerekir."),("PS5 Bluetooth kulaklık destekler mi?","Kendi başına desteklemez. Jailbreak'li PS5'te bu program kulaklığı kendisi bağlar. Gerçek PS5'te çalışıyor."),("Xbox kolunda titreşim çalışır mı?","Evet. PS5 oyunlarının titreşimi kolun iki motoruna çevrilir, ince dokular DualSense'teki gibi hissedilmez."),("Hangi PS5 yazılımı gerekir?","ELF yükleyicisi çalışan jailbreak'li bir PS5. 14.42'de denendi."),("Sorun çıkarsa ne yapmalıyım?",f"Panelde <b>Teknik kayıt</b>'ı kopyala ve <a href=\"{G}/issues\">GitHub Issues</a>'a yapıştır. Eski bir sürüme dönmek istersen hepsi <a href=\"{G}/releases\">Releases</a> sayfasında.")]),
 foot=('Destek ol','PS5 programı ücretsiz ve açık kaynaklı (GPL-3.0). Destek isteğe bağlı.','Sony, Nintendo veya Microsoft ile bağlantılı değildir. Ekran görüntüleri gerçek arayüzdür, bilgisayarda taklit cihazlarla alındı.'),big='Büyüt',close='Kapat',pick='Kolunu seç',shots='Ekran görüntüleri'),
'en':dict(file='en.html',url=U+'README.en.html',other=('./','Türkçe'),title="Use an Xbox controller and Bluetooth headphones on PS5",
 desc="Free payload for a jailbroken PS5: Xbox, Switch, PS4 and 8BitDo controllers, Bluetooth headphones, keyboard, mouse and racing wheels. With pictures for every step.",
 h1="Play PS5 with your Xbox controller",lead="Xbox, Switch, PS4 and 8BitDo controllers work on the PS5 as if they were a DualSense. Bluetooth headphones, keyboards, mice and wheels connect too. Free, with no extra adapter.",
 dl='Download the payload',gh='GitHub page',need="Needs a jailbroken PS5. Latest version: panel%d."%NEW,
 nav=[('kurulum','Setup'),('kollar','Controllers'),('kulaklik','Headphones'),('klavye','Keyboard and mouse'),('direksiyon','Wheels'),('ayarlar','Settings'),('bilgisayar','PC program'),('denenen','What is tested?'),('sorular','Questions')],
 setup=('How to set it up',["<b>Download the payload.</b> It is a single ELF file.","<b>Send it to the PS5.</b> Have your ELF loader running, then send the file to the PS5's IP address, port 9021. With Python on a computer, the tool in the repository does it: <code>python3 send_payload.py PS5_IP file.elf</code>","<b>Open the panel.</b> Use the tile with the cats in Media on the PS5, or open <code>http://PS5_IP:8095</code> on a phone on the same network.","<b>Connect your device.</b> Pick your controller below and follow the steps. Once it connects, pick your user on the PS5."],[('arama','The panel waits for a controller'),('kol','Connected: the page turns green'),('cok-kol','Several controllers at once')]),
 pads=('How to connect your controller','Pick yours. The picture shows what you will see.',[
  ('xbox','Xbox',["Pick <b>Xbox</b> in the panel.","Hold the small pairing button on the top edge until the light blinks fast.","When the page turns green, pick your user."],'A USB cable works too, just plug it in.'),
  ('ds4','PS4 (DualShock 4)',["Pick <b>DualShock 4</b> in the panel.","Hold <b>Share</b> and <b>PS</b> together until the light bar blinks fast.","When the page turns green, pick your user."],''),
  ('ds3','PS3 (DualShock 3)',["Plug it into the PS5.","When the screen says “DualShock 3 tanıtıldı”, unplug it.","Press <b>PS</b>."],'The cable is needed the first time only, and has to carry data.'),
  ('pro','Switch Pro',["Pick <b>Switch Pro</b> in the panel.","Hold the small button next to the charging port until the lights run back and forth.","When the page turns green, pick your user."],'The Switch 2 Pro works the same way.'),
  ('joy','Joy-Con',["Pick <b>Joy-Con</b> in the panel.","Hold the small round button on the same edge as SL and SR.","Pair one, then the other. They become one controller."],'Joy-Con do not work over USB.'),
  ('bit','8BitDo',["Switch it on in Switch mode: set the switch on its back to S, or press Y and Start together.","Hold the pairing button for 3 seconds.","When the page turns green, pick your user."],''),
  ('other','Another one',["Put it in pairing mode. On most, a small button on top or Home is held for a few seconds.","The panel finds it once the light blinks fast."],'Wired USB controllers and 2.4 GHz dongles only need to be plugged in.')]),
 hp=('How to connect headphones',"The game's sound goes to the headphones. The TV keeps playing, and the microphone does not work.",[
  ('Bluetooth headphones',["Connect your controller first.","Put the headphones in pairing mode.","Tap <b>Find headphones</b> in the panel.","They are ready when it says “connected and playing”."],"To connect a controller while sound plays, press <b>Make way for the DualSense</b> first. The sound is a little late. With a DualSense on Bluetooth, vibration can break it up, so use the DualSense on its cable."),
  ('3.5 mm headphones in a controller',["DualShock 4: works by cable and over Bluetooth.","Xbox and Switch 2 Pro: connect the controller with a USB cable.","Plug the headphones into the controller and the sound starts by itself."],"An Xbox controller carries no sound over Bluetooth."),
  ('USB headphones',["Plug them into the PS5 first. It plays to most by itself.","If they stay silent, pick <b>Play from here</b> in the panel."],'')],[('kulaklik-ara','Searching for headphones'),('kulaklik','Headphones connected'),('kulaklik-kol','3.5 mm and USB options')]),
 kb=('How to use a keyboard and mouse','The game that runs is recognised and the keys of its PC version load by themselves. A game without a set borrows from a similar one.',[
  ('USB',["Switch on <b>Keyboard and mouse</b> in the panel.","Plug them into the PS5."],''),
  ('Bluetooth',["Put the device in pairing mode and tap <b>Search Bluetooth</b>.","If a code appears, type it on the keyboard and press Enter."],"If it is in the PS5's own Bluetooth list, delete it there first."),
  ("Use a computer's",["Switch on <b>Use a computer's</b> in the panel.","Open <code>http://PS5_IP:8095/play</code> on the computer and click the page."],''),
  ('See the keys on your phone',["Start the game and open the panel on your phone.","The card <b>Keys for</b> your game shows what each key does."],''),
  ('One key for several buttons',["Under <b>One key for several buttons</b>, pick L3 and R3, for example.","Tap <b>Choose the key</b>, then press V on the keyboard."],'From then on V presses both.'),
  ('GTA VI',["Switch on <b>GTA VI: 1:1 mouse</b>.","The keys change by themselves in vehicles."],"It writes to the game's memory. Use it in single player only; online it can get your account banned.")],[('kart','Key card of the game'),('birlesik','One key for several buttons'),('klavye','The keyboard and mouse section'),('kod','Code for a Bluetooth keyboard'),('gta','Using a computer, and GTA VI'),('tuslar',"Every game's keys can be changed")],('pc','The page on the computer')),
 wh=('How to connect a racing wheel','Logitech, Thrustmaster, Fanatec, Moza, Hori and others. <a href="docs/WHEELS.html">List of models</a>',[
  ('Plug in and drive',["Switch on <b>Racing wheel</b> in the panel and plug the wheel in over USB.","Use it together with your controller: the gas starts driving, walking with the left stick ends it."],'There is no force feedback from the game.'),
  ('Teach the pedals',["Tap <b>Teach pedals and buttons</b>.","Press the pedal that the page names, one after the other."],'')],[('direksiyon','Angle and pedals, live'),('ogret','Teaching the pedals')]),
 st=('How to change buttons and vibration','Settings are kept and apply again when the controller reconnects.',[
  ('Change buttons',["Tap <b>Change buttons</b> under your controller.","Left is your controller's button, right is what it does on the PS5. Pick on the right.","Press a button on the controller and its row lights up."],''),
  ('M1, M2 and paddles',["Tap <b>Change buttons</b> and scroll to <b>Extra buttons</b>.","Press the extra button and its row opens. Pick what it presses, such as triangle and square.","No row? Tap <b>Teach an extra button</b>, let go of the controller, then press the button 3 times."],"Works over Bluetooth too. If the button only imitates another one, first give it two in the controller's own settings, such as Select + L3."),
  ('Vibration strength',["Pick Light, Normal or Strong in the <b>vibration</b> section."],"For games with no vibration of their own, it can be made from the game's sound."),
  ('Controller speaker (PS4 controller)',["Under <b>Controller speaker</b> in the panel, pick <b>Automatic</b>.","Try it with <b>Test sound</b>, then open the game."],"Plays what a game sends to the DualSense's speaker. Tried with Astro Bot. It changes the game's memory: before you play online, pick <b>Astro only</b> and restart the game, or your account could be banned.")],[('tus-ayarlama','Button mapping'),('ek-tus','Extra buttons: P1 = square + triangle'),('titresim','Vibration settings')]),
 pc=('Bitterpanda PC for Windows',"Uses the speaker and triggers of a DualShock 4 or DualSense in PC games. Windows 10 and 11, 64-bit.","<b>In the works, no download yet.</b> It has not been tried on a real Windows computer with a real controller.",[
  ('Controller speaker',["In the panel, pick what plays next to your game: all sound, only speech, or only radio and phone voices.","Try it with <b>Play a test sound</b>."],"PC games send no separate sound to the controller. The program picks it out of the game's sound and can miss some. A DualSense's speaker works by cable only."),
  ('DualSense triggers',["Pick what L2 and R2 do in your game.","If you have a mod made for DSX, open the game and the program listens to it."],"By cable and over Bluetooth."),
  ('Show as an Xbox controller',["Install the ViGEmBus driver and restart the computer.","Switch your controller on under <b>Show as an Xbox controller</b>.","If a game sees the controller twice, install HidHide too."],"For PlayStation and other controllers, wheels, keyboard and mouse. Vibration, gyro aiming, button mapping and M1–M4 work here.")],'The Bitterpanda PC panel',f"The drivers <a href=\"https://github.com/nefarius/ViGEmBus\">ViGEmBus</a> and <a href=\"https://github.com/nefarius/HidHide\">HidHide</a> are by Nefarius Software Solutions. Unlike the PS5 payload, the PC program will be closed source."),
 tested=("What is tested?",[("Works on a real PS5 (14.42)","Xbox, Nintendo Switch, PS4 and DualSense controllers. Bluetooth vibration on Xbox and PS4. Bluetooth headphones. In Astro Bot, the DualShock 4's speaker and the frog gloves."),("Only tested in simulation","Wired headphones, keyboard, mouse, wheels, extra buttons, the GTA VI part and the other controllers."),("Not supported","Xbox 360 wireless receiver, Xbox One wireless adapter, Joy-Con over USB.")]),
 faq=('Questions',[("Does it work without a jailbreak?","No. On a PS5 without a jailbreak, an Xbox controller needs a separate USB adapter."),("Does the PS5 support Bluetooth headphones?","Not by itself. On a jailbroken PS5 this payload connects them. It works on a real PS5."),("Does vibration work on an Xbox controller?","Yes. The vibration of PS5 games is turned into speeds for the two motors. Fine textures do not feel as they do on a DualSense."),("Which firmware do I need?","A jailbroken PS5 that runs an ELF loader. Tried on 14.42."),("What if something goes wrong?",f"Copy the <b>technical log</b> in the panel and paste it into <a href=\"{G}/issues\">GitHub Issues</a>. Older versions are all on the <a href=\"{G}/releases\">Releases</a> page.")]),
 foot=('Support','The PS5 payload is free and open source (GPL-3.0). Support is optional.','Not affiliated with Sony, Nintendo or Microsoft. The screenshots show the real panel, captured on a computer with simulated devices.'),big='Enlarge',close='Close',pick='Pick your controller',shots='Screenshots')}
CSS='''
@font-face{font-family:Overpass;font-weight:100 900;font-display:swap;src:url(docs/img/web/overpass-latin.woff2) format("woff2");unicode-range:U+20-7E,U+A0-FF,U+2013,U+2019,U+201C,U+201D,U+2026}
@font-face{font-family:Overpass;font-weight:100 900;font-display:swap;src:url(docs/img/web/overpass-latin-ext.woff2) format("woff2");unicode-range:U+11E,U+11F,U+130,U+131,U+15E,U+15F}
:root{--ink:#13212b;--paper:#e9eef1;--yellow:#ffc22e;--green:#0a7a4c;--navy:#1d3a8f;--red:#b8323f}
*{box-sizing:border-box}[hidden]{display:none!important}html{scroll-behavior:smooth;scroll-padding-top:4rem}
body{margin:0;font:400 1.125rem/1.55 Overpass,system-ui,sans-serif;color:var(--ink);background:var(--paper)}
img{display:block;max-width:100%;height:auto}a{color:inherit}
:focus-visible{outline:3px solid currentColor;outline-offset:3px}
.in{width:min(72rem,100% - 2.5rem);margin:auto}
.band{--fg:var(--ink);--bg:var(--paper);background:var(--bg);color:var(--fg);padding:4.5rem 0 5rem;position:relative}
.band.y{--bg:var(--yellow)}.band.g{--bg:var(--green);--fg:#fff}.band.n{--bg:var(--navy);--fg:#fff}.band.k{--bg:var(--ink);--fg:#fff}
h1,h2,h3{line-height:1.08;margin:0;text-wrap:balance}
h1{font-size:clamp(2.75rem,8.5vw,5.5rem);font-weight:850;letter-spacing:-.025em}
h2{font-size:clamp(2rem,5vw,3.25rem);font-weight:800;letter-spacing:-.015em;max-width:16em}
h3{font-size:1.375rem;font-weight:750}
p{margin:.9rem 0 0;max-width:36em}.lead{font-size:1.25rem}
code{font:600 .92em ui-monospace,monospace;overflow-wrap:anywhere}
.top{background:var(--yellow);position:sticky;top:0;z-index:5;border-bottom:2px solid var(--ink)}
.top .in{display:flex;gap:1.25rem;align-items:center;overflow-x:auto;scrollbar-width:none;white-space:nowrap;height:3.25rem;font-weight:650;font-size:1rem}
.top a{text-decoration:none;padding:.4rem 0}.top a:hover{text-decoration:underline;text-underline-offset:.3em}.top .lang{margin-left:auto;position:sticky;right:0;background:var(--yellow);padding-left:1rem;box-shadow:-1rem 0 1rem var(--yellow);text-decoration:underline;text-underline-offset:.25em}
.hero{padding:3.5rem 0 0;overflow:hidden}.hero .in{display:grid;gap:3rem}
.go{display:flex;flex-wrap:wrap;gap:.75rem;margin-top:1.75rem}
.b{display:inline-block;padding:.95rem 1.4rem .8rem;border-radius:.6rem;font-weight:750;text-decoration:none;border:2px solid var(--fg);color:var(--fg)}
.b.f{background:var(--fg);color:var(--bg)}.b:hover{text-decoration:underline;text-underline-offset:.25em}
.need{font-weight:650;font-size:1rem}
.trio{display:flex;justify-content:center;align-items:flex-end;position:relative;margin:0 -1rem}
.trio a{width:38%;max-width:17rem;margin:0 -2.5%;position:relative}.trio a img{border-radius:1.5rem 1.5rem 0 0;border:4px solid var(--ink);border-bottom:0;aspect-ratio:390/620;object-fit:cover;object-position:top}
.trio a:nth-child(2){z-index:2;width:44%}.trio a:nth-child(1),.trio a:nth-child(3){margin-bottom:0}
.seam{position:absolute;right:max(1.25rem,calc(50% - 36rem));top:0;width:clamp(8.5rem,24vw,15rem);transform:translateY(-62%);z-index:3;overflow:visible;pointer-events:none}
.seam+.in h2{max-width:min(16em,100%)}
ol{margin:0;padding:0;list-style:none;counter-reset:n}
li{counter-increment:n;display:grid;grid-template-columns:2.1rem 1fr;gap:.75rem;margin-top:.9rem;max-width:36em}
li:before{content:counter(n);width:2.1rem;height:2.1rem;border-radius:50%;background:var(--fg);color:var(--bg);font-weight:800;display:grid;place-items:center;padding-top:.15em;line-height:1}
.steps{display:grid;gap:0 3rem;margin-top:1.5rem}.steps li{margin-top:1.4rem}
.how{display:grid;gap:2.75rem 3rem;margin-top:2.75rem}.how p{opacity:.88;font-size:1rem}
.shots{display:flex;gap:1.25rem;overflow-x:auto;margin:3rem -1.25rem 0;padding:.25rem 1.25rem 1rem;scroll-snap-type:x proximity;scrollbar-width:thin}
figure{margin:0;flex:0 0 min(17rem,70vw);scroll-snap-align:center}figure img{border-radius:1.25rem;border:3px solid var(--ink)}.k figure img,.n figure img,.g figure img{border-color:#fff}
figcaption{margin-top:.7rem;font-weight:600;font-size:1rem;line-height:1.35}
figure.w{flex-basis:auto;margin-top:2.5rem;max-width:56rem}
.tabs{display:flex;flex-wrap:wrap;gap:.6rem;margin:2rem 0 0}.tabs button{font:700 1.0625rem Overpass,sans-serif;padding:.75rem 1.1rem .6rem;border-radius:.6rem;border:2px solid var(--ink);background:none;color:var(--ink);cursor:pointer}
.tabs button[aria-selected=true]{background:var(--ink);color:var(--yellow)}
.pad{display:grid;gap:2rem;margin-top:2.5rem;align-items:center}.pad figure{width:min(17rem,75vw)}.pad h3{font-size:2rem}
.test{display:grid;gap:1.75rem;margin-top:2rem}.test div{border-top:4px solid var(--ink);padding-top:1rem}.test div:first-child{border-color:var(--green)}.test div:last-child{border-color:var(--red)}
details{border-top:2px solid var(--ink);max-width:48rem}details:last-of-type{border-bottom:2px solid var(--ink)}summary{font-weight:700;font-size:1.25rem;padding:1.1rem 0 .95rem;cursor:pointer}details p{margin:0 0 1.25rem}
dialog{border:0;padding:0;background:none;max-width:none;max-height:none}dialog::backdrop{background:rgb(10 18 24/.9)}dialog img{max-width:94vw;max-height:88vh;border-radius:1rem}dialog button{position:fixed;top:1rem;right:1rem;font:700 1rem Overpass,sans-serif;padding:.8rem 1.1rem .65rem;border:0;border-radius:.6rem;background:var(--yellow);color:var(--ink)}
.end small{display:block;margin-top:2.5rem;opacity:.8;max-width:44em}
@media(min-width:52rem){.hero .in{grid-template-columns:1.05fr 1fr;align-items:end}.hero .txt{padding-bottom:4.5rem}.trio a{width:42%}.trio a:nth-child(2){width:48%}.steps{grid-template-columns:1fr 1fr}.how{grid-template-columns:repeat(auto-fit,minmax(18rem,1fr))}.pad{grid-template-columns:1fr 19rem}.pad figure{width:19rem}.test{grid-template-columns:repeat(3,1fr)}.band{padding:6.5rem 0 7rem}.hero{padding:4rem 0 0}figure{flex-basis:17.5rem}}
@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}}
'''
JS='''
(function(){var t=document.querySelector('.tabs'),p=[].slice.call(document.querySelectorAll('.pad')),b=[].slice.call(t.children);t.hidden=false;
function pick(i,f){b.forEach(function(x,k){x.setAttribute('aria-selected',k===i);x.tabIndex=k===i?0:-1;p[k].hidden=k!==i});if(f)b[i].focus()}
b.forEach(function(x,i){x.onclick=function(){pick(i)};x.onkeydown=function(e){var d=e.key==='ArrowRight'?1:e.key==='ArrowLeft'?-1:0;if(d){e.preventDefault();pick((i+d+b.length)%b.length,1)}}});pick(0);
var d=document.querySelector('dialog'),m=d.querySelector('img');if(d.showModal){document.addEventListener('click',function(e){var a=e.target.closest('a[data-big]');if(a){e.preventDefault();m.src=a.href;m.alt=a.querySelector('img').alt;d.showModal()}});d.onclick=function(){d.close()}}})();
'''
from PIL import Image
def img(n,l,alt,lazy=True):
    f=f'docs/img/web/{n}-{l}.webp'; w,h=Image.open(R+'/'+f).size
    return f'<a href="{f}" data-big title="{T[l]["big"]}"><img src="{f}" width="{w}" height="{h}" alt="{escape(alt)}"{" loading=lazy" if lazy else ""}></a>'
def fig(n,l,c,k=''): return f'<figure{k}>{img(n,l,c)}<figcaption>{c}</figcaption></figure>'
ol=lambda a,c='':f'<ol{c}>'+''.join(f'<li><span>{x}</span></li>' for x in a)+'</ol>'
how=lambda a:'<div class="how">'+''.join(f'<div><h3>{h}</h3>{ol(s)}{f"<p>{n}</p>" if n else ""}</div>' for h,s,n in a)+'</div>'
def shots(a,l): return f'<div class="shots" tabindex="0" role="group" aria-label="{T[l]["shots"]}">'+''.join(fig(n,l,c) for n,c in a)+'</div>'
def cat(n): return f'<svg class="seam" viewBox="0 0 200 130" aria-hidden="true"><use href="#c-{n}"/></svg>'
def band(i,c,k,body): return f'<section id="{i}" class="band {c}">{cat(k) if k else ""}<div class="in">{body}</div></section>\n'
strip=lambda s:__import__('re').sub('<[^>]+>','',s)
for l,t in T.items():
    a,b=t['setup'],t['pads']
    ld=[{"@context":"https://schema.org","@type":"SoftwareApplication","name":"Ower's Bitterpanda x controller","operatingSystem":"PlayStation 5","applicationCategory":"UtilitiesApplication","softwareVersion":"0.6.0-panel%d"%NEW,"description":t['desc'],"url":t['url'],"downloadUrl":G+"/releases/latest","license":"https://www.gnu.org/licenses/gpl-3.0.html","offers":{"@type":"Offer","price":"0","priceCurrency":"USD"}},
        {"@context":"https://schema.org","@type":"FAQPage","mainEntity":[{"@type":"Question","name":q,"acceptedAnswer":{"@type":"Answer","text":strip(x)}} for q,x in t['faq'][1]]}]
    h=('---\nlayout: null\n'+('permalink: /README.en.html\n' if l=='en' else '')+'---\n'+f'''<!DOCTYPE html>
<html lang="{l}"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="google-site-verification" content="WIJwsAiwmUh0GBa01jtUCAEhFgkFDSR0HefPqyhkGoY" />
<title>{t['title']} | Ower’s Bitterpanda x controller</title><meta name="description" content="{escape(t['desc'])}">
<link rel="canonical" href="{t['url']}"><link rel="alternate" hreflang="tr" href="{U}"><link rel="alternate" hreflang="en" href="{U}README.en.html">
<meta property="og:title" content="{t['title']}"><meta property="og:description" content="{escape(t['desc'])}"><meta property="og:url" content="{t['url']}"><meta property="og:type" content="website"><meta property="og:image" content="{U}docs/img/web/paylas-{l}.jpg"><meta name="twitter:card" content="summary_large_image"><meta name="theme-color" content="#ffc22e">
<link rel="icon" href="docs/img/web/icon.png"><style>{CSS}</style><script type="application/ld+json">{json.dumps(ld,ensure_ascii=False)}</script></head><body>
<svg width="0" height="0" style="position:absolute" aria-hidden="true">{cats.symbols(('hp','kb','mouse','wheel'))}</svg>
<nav class="top"><div class="in">{''.join(f'<a href="#{i}">{n}</a>' for i,n in t['nav'])}<a class="lang" href="{t['other'][0]}">{t['other'][1]}</a></div></nav>
<main><section class="band y hero"><div class="in"><div class="txt"><h1>{t['h1']}</h1><p class="lead">{t['lead']}</p><div class="go"><a class="b f" href="{ELF}">{t['dl']}</a><a class="b" href="{G}">{t['gh']}</a></div><p class="need">{t['need']}</p></div>
<div class="trio">{img('kol-xbox',l,a[2][0][1],False)}{img('kol',l,a[2][1][1],False)}{img('kulaklik',l,t['hp'][4-1][1][1] if 0 else t['hp'][3][1][1],False)}</div></div></section>
'''+band('kurulum','','',f'<h2>{a[0]}</h2>'+ol(a[1],' class="steps"')+shots(a[2],l))
    +band('kollar','y','',f'<h2>{b[0]}</h2><p class="lead">{b[1]}</p><div class="tabs" role="tablist" aria-label="{t["pick"]}" hidden>'+''.join(f'<button role="tab" id="t-{k}" aria-controls="p-{k}">{n}</button>' for k,n,_,_ in b[2])+'</div>'+''.join(f'<div class="pad" role="tabpanel" id="p-{k}" aria-labelledby="t-{k}"><div><h3>{n}</h3>{ol(s)}{f"<p>{e}</p>" if e else ""}</div><figure>{img("kol-"+k,l,n)}</figure></div>' for k,n,s,e in b[2]))
    +band('kulaklik','n','hp',f'<h2>{t["hp"][0]}</h2><p class="lead">{t["hp"][1]}</p>'+how(t['hp'][2])+shots(t['hp'][3],l))
    +band('klavye','','kb',f'<h2>{t["kb"][0]}</h2><p class="lead">{t["kb"][1]}</p>'+how(t['kb'][2])+shots(t['kb'][3],l)+fig(t['kb'][4][0],l,t['kb'][4][1],' class="w"'))
    +band('direksiyon','g','wheel',f'<h2>{t["wh"][0]}</h2><p class="lead">{t["wh"][1]}</p>'+how(t['wh'][2])+shots(t['wh'][3],l))
    +band('ayarlar','','',f'<h2>{t["st"][0]}</h2><p class="lead">{t["st"][1]}</p>'+how(t['st'][2])+shots(t['st'][3],l))
    +band('bilgisayar','n','',f'<h2>{t["pc"][0]}</h2><p class="lead">{t["pc"][1]}</p><p>{t["pc"][2]}</p>'+how(t['pc'][3])+fig('bilgisayar',l,t['pc'][4],' class="w"')+f'<p>{t["pc"][5]}</p>')
    +band('denendi','','',f'<h2 id="denenen">{t["tested"][0]}</h2><div class="test">'+''.join(f'<div><h3>{x}</h3><p>{y}</p></div>' for x,y in t['tested'][1])+'</div>'
      +f'<h2 id="sorular" style="margin:6rem 0 1.75rem">{t["faq"][0]}</h2>'+''.join(f'<details><summary>{q}</summary><p>{x}</p></details>' for q,x in t['faq'][1]))
    +'</main>\n<footer class="band k end"><div class="in">'+f'<h2>{t["foot"][0]}</h2><p class="lead">{t["foot"][1]}</p><div class="go"><a class="b f" href="https://kreosus.com/bos7873228">Kreosus</a><a class="b f" href="https://buymeacoffee.com/omerbaho">Buy Me a Coffee</a><a class="b" href="{G}">GitHub</a></div><small>{t["foot"][2]}</small></div></footer>\n<dialog><img alt=""><button>{t["close"]}</button></dialog><script>{JS}</script></body></html>\n')
    assert '{{' not in h and '{%' not in h; open(R+'/'+t['file'],'w',encoding='utf8').write(h); print(t['file'],len(h))
