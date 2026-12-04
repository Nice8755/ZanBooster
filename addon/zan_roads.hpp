#pragma once
// zan_roads.hpp (4.20.54): รายชื่อรูปถนนของเกมที่ตรวจแล้ว (แบบม็อดถนน: เปลี่ยนเฉพาะรูปในรายชื่อ)
// สร้างจาก Zan_Tex.ini บนเครื่องเจ้าของด้วย tools/zan-tex-to-hpp.py · k = เลขหมวดใน KINDS (0 = ไม่ใช่/กันตัวหาเองจับผิด, 1 ถนน, 2 ทางเดิน, 10 เมฆ, 15 น้ำ ...)
// รหัส = tex_hash ของข้อมูลรูปตอนเกมโหลด (เหมือนกันทุกเครื่อง เพราะไฟล์เกมเดียวกัน)
struct zan_builtin { unsigned long long h; int k; };
static const zan_builtin ZAN_ROADS[] = {
	{ 0ull, -1 }, // ตัวปิดท้าย (ไม่ใช้)
};
