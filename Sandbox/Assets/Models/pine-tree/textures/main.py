from PIL import Image

diffuse = Image.open("Tree_Diffuse.png").convert("RGBA")
mask = Image.open("Tree_Alpha.png").convert("L")

diffuse.putalpha(mask)
diffuse.save("Tree_Diffuse_Fixed.png")