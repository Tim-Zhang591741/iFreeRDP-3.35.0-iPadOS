# 把收到的指针图按两种透明度解释叠到无指针画面上，与内嵌指针的画面比较：cmp.py 本地目录 内嵌目录
import sys
P={'arrow':(160,300),'text':(480,300),'hand':(800,300)}
def ppm(f):
    b=open(f,'rb').read().split(b'\n',3); w,h=map(int,b[1].split()); return w,h,b[3]
for n,(px,py) in P.items():
    w,h,L=ppm(f'{sys.argv[1]}/{n}.ppm'); _,_,E=ppm(f'{sys.argv[2]}/{n}.ppm')
    c=open(f'{sys.argv[1]}/{n}.cur','rb').read(); k=c.index(b'\n'); s,cw,ch,hx,hy=map(int,c[:k].split()); C=c[k+1:]
    semi=sum(0<C[i+3]<255 for i in range(0,len(C),4)); over=sum(max(C[i:i+3])>C[i+3] for i in range(0,len(C),4))
    def err(mode,dx=0,dy=0):
        t=m=k=0
        for y in range(-8,ch+8):
            for x in range(-8,cw+8):
                X=px-hx+x+dx;Y=py-hy+y+dy
                if not(0<=X<w and 0<=Y<h): continue
                o=(Y*w+X)*3; a=(0,0,0,0)
                if 0<=x<cw and 0<=y<ch: a=C[(y*cw+x)*4:(y*cw+x)*4+4]
                for q in range(3):
                    v=a[q]+L[o+q]*(255-a[3])/255 if mode=='pre' else (a[q]*a[3]+L[o+q]*(255-a[3]))/255
                    if mode=='no': v=L[o+q]
                    d=abs(min(v,255)-E[o+q]); t+=d; m=max(m,d); k+=1
        return f'{t/k:.2f}/{m:.0f}'
    print(n,f'{cw}x{ch} 半透明像素={semi} 颜色大于透明度={over}','平均/最大误差 预乘',err('pre'),'直通',err('str'),'不画',err('no'),'偏1像素',err('pre',1),err('pre',0,1))
