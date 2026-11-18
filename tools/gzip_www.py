# -*- coding: utf-8 -*-
# 压缩 www/index.html -> index.html.gz（固件内嵌，浏览器支持 gzip 时优先下发）
# 用法: python tools/gzip_www.py   （改完 index.html 后重新跑一次再编译）
import gzip, os, sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = os.path.join(root, 'idf', 'main', 'www', 'index.html')
dst = src + '.gz'

data = open(src, 'rb').read()
gz = gzip.compress(data, 9)
open(dst, 'wb').write(gz)
print('raw %d -> gz %d (%.1f%%)' % (len(data), len(gz), len(gz) / len(data) * 100))
