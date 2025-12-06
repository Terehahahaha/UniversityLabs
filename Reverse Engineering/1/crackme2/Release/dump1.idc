import ida_bytes, ida_kernwin

# Адреса возьми из Segments окна (у тебя они такие):
start = 0x00341000      # начало секции UPX0
end   = 0x0034C000      # конец секции UPX0

# Читаем байты из памяти
data = ida_bytes.get_bytes(start, end - start)

# Путь для сохранения файла (измени, если хочешь)
out_path = r"C:\Users\Admin\Desktop\crackme2_upx0.bin"

# Записываем в файл
with open(out_path, "wb") as f:
    f.write(data)

ida_kernwin.info(f"✅ Dump saved!\n{out_path}\n{hex(start)} - {hex(end)} ({hex(end-start)} bytes)")
