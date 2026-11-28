Vocal Choir - VST3 เสียงประสานหลายชั้นแบบกว้าง ตามคีย์ (Windows)

วิธี build (ไม่ต้องลงโปรแกรมอะไรเลย):
1. ล็อกอิน github.com (ฟรี) -> New repository -> ตั้งชื่อ VocalChoir -> Create
2. กด "uploading an existing file" ลากไฟล์ทั้งหมดในโฟลเดอร์นี้ใส่ (รวมโฟลเดอร์ .github)
   ถ้าลากโฟลเดอร์ .github ไม่ติด: Add file -> Create new file
   พิมพ์ชื่อ .github/workflows/build.yml แล้ววางเนื้อหาไฟล์
3. Commit changes
4. แท็บ Actions รอ 5-10 นาทีจนเป็นเครื่องหมายถูกสีเขียว
5. คลิกรันนั้น เลื่อนลงล่างสุด Artifacts -> โหลด VocalChoir-VST3
6. แตก zip แล้ววางโฟลเดอร์ "Vocal Choir.vst3" ใน
   C:\Program Files\Common Files\VST3
7. FL Studio -> Options -> Manage plugins -> Find installed plugins

วิธีใช้:
- ใส่บนแทร็กเสียงร้อง "ที่ร้องทีละโน้ต ไม่มีเครื่องดนตรีปน"
- ตั้ง Key และ Scale ให้ตรงกับเพลง (ค่าเริ่มต้น E Major)
- Voice 1-4 Degree = ขั้นของ scale เหนือ/ใต้โน้ตที่ร้อง (2 = คู่ 3 บน, 4 = คู่ 5 บน, -2 = คู่ 3 ล่าง, 7 = อ็อกเทฟบน)
- Voice Level = ความดังของแต่ละชั้น, Stereo Width = ความกว้าง
- ถ้าเลือก Scale = Chromatic จะกลายเป็นเลื่อนระดับเสียงคงที่เป็นเซมิโทน
