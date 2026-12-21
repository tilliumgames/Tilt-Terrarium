from PIL import Image, ImageDraw, ImageFont
import wave, struct, math

# ---------- icon 48x48 ----------
S = 8
im = Image.new("RGBA", (48*S, 48*S), (0,0,0,0))
d = ImageDraw.Draw(im)
d.rounded_rectangle((2*S,2*S,46*S,46*S), radius=7*S, fill=(40,34,60,255))
# sky gradient inside glass box
for y in range(5*S, 43*S):
    t = (y-5*S)/(38*S)
    c = (int(90+100*t), int(170+60*t), int(255-20*t), 255)
    d.line((5*S,y,43*S,y), fill=c)
# hills + ground
d.ellipse((-6*S,30*S,26*S,60*S), fill=(70,170,90,255))
d.ellipse((16*S,26*S,60*S,64*S), fill=(90,190,100,255))
d.rectangle((5*S,40*S,43*S,43*S), fill=(120,80,50,255))
# critter
d.ellipse((17*S,28*S,31*S,38*S), fill=(255,150,60,255))
d.ellipse((27*S,29*S,30*S,32*S), fill=(255,255,255,255))
d.ellipse((28*S,30*S,29.6*S,31.6*S), fill=(20,20,30,255))
d.polygon([(19*S,28.5*S),(21*S,24*S),(23*S,28.5*S)], fill=(255,150,60,255))
d.rectangle((19*S,37*S,21*S,40*S), fill=(200,110,40,255))
d.rectangle((26*S,37*S,28*S,40*S), fill=(200,110,40,255))
# flower
d.line((10*S,40*S,10*S,33*S), fill=(40,140,60,255), width=S)
d.ellipse((8*S,30*S,12*S,34*S), fill=(255,100,160,255))
# glass frame + glare
d.rounded_rectangle((4*S,4*S,44*S,44*S), radius=5*S, outline=(220,235,255,255), width=int(1.5*S))
d.polygon([(8*S,6*S),(16*S,6*S),(8*S,20*S)], fill=(255,255,255,70))
im.resize((48,48), Image.LANCZOS).save("assets/icon.png")

# ---------- banner 256x128 ----------
b = Image.new("RGB", (256,128))
bd = ImageDraw.Draw(b)
for y in range(128):
    t=y/127
    bd.line((0,y,256,y), fill=(int(40+150*t), int(90+120*t), int(200+40*t)))
bd.ellipse((-60,78,160,200), fill=(70,170,90))
bd.ellipse((90,88,330,210), fill=(90,190,100))
bd.rectangle((0,112,256,128), fill=(120,80,50))
bd.ellipse((176,74,214,104), fill=(255,150,60))
bd.ellipse((200,80,208,88), fill=(255,255,255)); bd.ellipse((203,82,207,86), fill=(20,20,30))
bd.polygon([(181,76),(187,62),(193,76)], fill=(255,150,60))
try:
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 30)
    f2 = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 14)
except Exception:
    f = f2 = ImageFont.load_default()
bd.text((14,14),"Tilt Terrarium", font=f, fill=(255,255,255), stroke_width=2, stroke_fill=(30,50,90))
bd.text((16,54),"a tiny living world", font=f2, fill=(255,255,255), stroke_width=1, stroke_fill=(30,50,90))
b.save("assets/banner.png")

# ---------- banner jingle ----------
rate=22050
notes=[(523.25,0.25),(659.25,0.25),(783.99,0.25),(1046.5,0.6)]
frames=[]
for f0,dur in notes:
    n=int(rate*dur)
    for i in range(n):
        env=min(1,i/300)*max(0,1-i/n)**1.5
        frames.append(int(9000*env*(math.sin(2*math.pi*f0*i/rate)+0.3*math.sin(4*math.pi*f0*i/rate))))
w=wave.open("assets/audio.wav","wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
w.writeframes(b"".join(struct.pack("<h",max(-32767,min(32767,s))) for s in frames)); w.close()
print("assets ok")
