import cv2
import numpy as np
import os

input_path = 'image.png'
output_dir = 'parts_clean'

# Загружаем изображение ВМЕСТЕ с прозрачностью (4 канала: BGRA)
img = cv2.imread(input_path, cv2.IMREAD_UNCHANGED)
if img is None:
    raise FileNotFoundError(f"Файл {input_path} не найден")

# Проверяем, есть ли у картинки прозрачный фон (4-й канал)
if img.shape[2] == 4:
    alpha_orig = img[:, :, 3]
    # Считаем деталью всё, что имеет непрозрачность выше 20
    _, thresh = cv2.threshold(alpha_orig, 20, 255, cv2.THRESH_BINARY)
    rgba = img.copy()
else:
    # Если прозрачности всё же нет (фон белый)
    gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)
    _, thresh = cv2.threshold(gray, 248, 255, cv2.THRESH_BINARY_INV)
    rgba = cv2.cvtColor(img, cv2.COLOR_BGR2BGRA)
    rgba[:, :, 3] = thresh

# Убираем мелкие точки, но не склеиваем соседние детали
kernel = np.ones((2, 2), np.uint8)
thresh_clean = cv2.morphologyEx(thresh, cv2.MORPH_OPEN, kernel)

# Находим внешние контуры деталей
contours, _ = cv2.findContours(thresh_clean, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)

# Отсеиваем случайный мусор меньше 20x20 пикселей
valid_contours = [cnt for cnt in contours if cv2.boundingRect(cnt)[2] > 20 and cv2.boundingRect(cnt)[3] > 20]

# Сортируем слева направо и сверху вниз
valid_contours.sort(key=lambda c: (cv2.boundingRect(c)[1] // 80, cv2.boundingRect(c)[0]))

os.makedirs(output_dir, exist_ok=True)
pad = 4
h_img, w_img = img.shape[:2]

for idx, cnt in enumerate(valid_contours, start=1):
    x, y, w, h = cv2.boundingRect(cnt)
    
    x1 = max(0, x - pad)
    y1 = max(0, y - pad)
    x2 = min(w_img, x + w + pad)
    y2 = min(h_img, y + h + pad)
    
    crop = rgba[y1:y2, x1:x2]
    filename = os.path.join(output_dir, f'detail_{idx:02d}.png')
    cv2.imwrite(filename, crop)

print(f'Готово! Сохранено {len(valid_contours)} деталей в папку "{output_dir}".')