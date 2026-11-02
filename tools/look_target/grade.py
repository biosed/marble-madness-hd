import sys
from PIL import Image,ImageFilter
import numpy as np
im=Image.open(sys.argv[1]).convert('RGB'); a=np.asarray(im,dtype=np.float32)/255
w=im.size[0]; bright=np.clip((a-.60)/.40,0,1)*a
bl=Image.fromarray((bright*255).astype('u1')); out=a.copy()
for r,g in ((.003,.30),(.010,.16),(.030,.10)):
    out=1-(1-out)*(1-np.asarray(bl.filter(ImageFilter.GaussianBlur(w*r)),dtype=np.float32)/255*g)
Image.fromarray((np.clip(out,0,1)*255).astype('u1')).save(sys.argv[2]); print('graded',sys.argv[2])
