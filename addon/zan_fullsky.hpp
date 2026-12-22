#pragma once
// 4.21.20 เปลี่ยนทั้งท้องฟ้า (เจ้าของสั่ง) · เอฟเฟกต์ ReShade ที่ตัวเสริมเขียนเอง (เหมือน ZanPetals.fx) ไม่แตะเกม
// ฟ้า = จุดที่ระยะลึก (depth ของ ReShade) ไกลสุด · อ่านระยะลึกไม่ได้ = ไม่วาดอะไรเลย ภาพเดิมของเกม
// ฟ้าหมุนตามกล้อง: ทิศกล้องมาจากค่าที่เกมส่งให้การ์ดจออยู่แล้ว (ZsRight/ZsUp/ZsFwd) · หาไม่เจอ = ฟ้านิ่งติดจอ
// HUD/แชท: เทียบภาพก่อนเกมวาด HUD (ZANSKYPRE) กับภาพจบเฟรม (ZANSKYFIN) จุดที่ต่าง = HUD ไม่ทับ
// 4.21.34 เจ้าของ: ฟ้าต้องไปตามเวลาในเมือง (SkyAuto): เช้าใช้แบบกลางวันที่เลือก ค่ำแล้วแบบกลางคืนค่อย ๆ โผล่ · เวลา = ความสว่างของท้องฟ้าจริงในเกม
// ออโรร่า/ทางช้างเผือกตอนนี้ = เติมแสงลงบนฟ้าของเกม เมฆ ดาว พระจันทร์ของเกมยังอยู่ (ไม่ใช่ภาพทับ)
// uniform ห้ามมีค่าเริ่มต้น (โหมด Performance จะกลายเป็นค่าคงที่ ตัวเสริมตั้งไม่ได้)
namespace zfsky {
constexpr const char *FILE_NAME = "ZanSky.fx";
constexpr const char *TECH = "ZanSky";
constexpr int N = 7; // รวมปิด
constexpr const char *NAMES[N] = { "ของเดิมของเกม", "ออโรร่า", "ทางช้างเผือก", "พระอาทิตย์ตก", "ฟ้าใสเมฆขาว", "นีออนม่วง", "พาสเทล" };
constexpr const char *SRC = R"FX(// ZanSky.fx - Zan Booster (ตัวเสริม Zan เขียนไฟล์นี้เอง แก้แล้วจะถูกเขียนทับ)
uniform float ZsTimer < source = "timer"; >;
uniform float4 ZsRight < source = "zan_right"; >; // xyz ขวา · w กว้างครึ่งจอ
uniform float4 ZsUp < source = "zan_up"; >;       // xyz บน · w สูงครึ่งจอ
uniform float4 ZsFwd < source = "zan_fwd"; >;     // xyz หน้า · w 1 = รู้ทิศกล้อง
uniform float4 ZsOpt < source = "zan_opt"; >;     // x แบบ · y ความเข้ม · z 1 = มีภาพก่อน HUD
uniform float4 ZsDay < source = "zan_sday"; >;     // x 1 = ตามเวลาในเมือง · y แบบกลางวัน · z แบบกลางคืน
texture ZsBack : COLOR;
texture ZsDepthT : DEPTH;
texture ZsPreT : ZANSKYPRE;
texture ZsFinT : ZANSKYFIN;
texture ZsStateA { Width = 1; Height = 1; Format = RGBA32F; };
texture ZsHalfT { Width = BUFFER_WIDTH / 2; Height = BUFFER_HEIGHT / 2; Format = RGBA16F; }; // 4.21.30 ออโรร่า/เมฆ/ทางช้างเผือกคำนวณครึ่งความละเอียด (ภาพนุ่มอยู่แล้ว) ดาวยังเต็ม
sampler ZsHalf { Texture = ZsHalfT; };
texture ZsClockA { Width = 1; Height = 1; Format = RGBA32F; };
texture ZsClockB { Width = 1; Height = 1; Format = RGBA32F; };
texture ZsStateB { Width = 1; Height = 1; Format = RGBA32F; };
sampler ZsS { Texture = ZsBack; };
sampler ZsDepth { Texture = ZsDepthT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZsPre { Texture = ZsPreT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZsFin { Texture = ZsFinT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZsCA { Texture = ZsClockA; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZsCB { Texture = ZsClockB; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
uniform float ZsFt < source = "frametime"; >;
sampler ZsA { Texture = ZsStateA; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZsB { Texture = ZsStateB; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };

void ZsVS(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
	uv.x = (id == 2) ? 2.0 : 0.0;
	uv.y = (id == 1) ? 2.0 : 0.0;
	pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float ZsFar(float d, float rev) { return rev > 0.5 ? step(d, 0.0000015) : step(0.9999985, d); }
float ZsDiff(float2 uv)
{
	float3 d = abs(tex2Dlod(ZsPre, float4(uv, 0, 0)).rgb - tex2Dlod(ZsFin, float4(uv, 0, 0)).rgb);
	return max(d.r, max(d.g, d.b));
}
// สภาพภาพ 1 จุด: x เคยเห็นระยะลึกจริง · y ระยะกลับด้าน (GTA) · z ส่วนของจอที่ต่างจากภาพก่อน HUD (เฉลี่ยช้า ๆ)
float4 ZsStatePS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 s = tex2Dlod(ZsB, float4(0.5, 0.5, 0, 0));
	float n0 = 0.0, n1 = 0.0, nm = 0.0, df = 0.0;
	[loop] for (int y = 0; y < 14; ++y) [loop] for (int x = 0; x < 24; ++x) {
		float2 p = float2((x + 0.5) / 24.0, (y + 0.5) / 14.0);
		float d = tex2Dlod(ZsDepth, float4(p, 0, 0)).x;
		if (d <= 0.0000015) n0 += 1.0; else if (d >= 0.9999985) n1 += 1.0; else nm += 1.0;
		df += step(0.04, ZsDiff(p));
	}
	if (nm > 6.0) {
		if (n0 != n1) s.y = n0 > n1 ? 1.0 : 0.0;
		s.z = lerp(s.z, df / 336.0, 0.002);
		s.x = 1.0;
	} else s.x -= 1.0 / 400.0; // ไม่เห็นของอะไรเลยนาน ๆ = ระยะลึกหาย (หน้าโหลด) เลิกวาด ไม่ให้ฟ้าท่วมจอ
	return float4(saturate(s.xyz), 1.0);
}
float4 ZsCopyPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return tex2Dlod(ZsA, float4(0.5, 0.5, 0, 0)); }

float ZsH2(float2 p) { float3 q = frac(p.xyx * 0.1031); q += dot(q, q.yzx + 33.33); return frac((q.x + q.y) * q.z); }
float3 ZsH3(float3 p) { p = frac(p * float3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yxz + 33.33); return frac((p.xxy + p.yxx) * p.zyx); }
float ZsN(float2 p)
{
	float2 i = floor(p), f = frac(p); f = f * f * (3.0 - 2.0 * f);
	return lerp(lerp(ZsH2(i), ZsH2(i + float2(1, 0)), f.x), lerp(ZsH2(i + float2(0, 1)), ZsH2(i + float2(1, 1)), f.x), f.y);
}
float ZsFbm(float2 p)
{
	float v = 0.0, a = 0.5;
	[unroll] for (int i = 0; i < 5; ++i) { v += a * ZsN(p); p = float2(p.x * 1.6 + p.y * 1.2, p.y * 1.6 - p.x * 1.2) + 7.3; a *= 0.5; }
	return v;
}
float3 ZsStars(float3 d, float sc, float dens, float t)
{
	float3 p = d * sc, c = floor(p), h = ZsH3(c);
	if (h.x > dens) return 0.0;
	float3 q = frac(p) - 0.5 - (ZsH3(c + 19.7) - 0.5) * 0.5;
	float b = smoothstep(0.20, 0.0, length(q)) * (0.45 + 1.1 * h.y * h.y * h.y);
	b *= 0.62 + 0.38 * sin(t * (1.0 + h.z * 2.5) + h.y * 40.0); // กระพริบเบา ๆ
	return b * lerp(float3(0.75, 0.85, 1.0), float3(1.0, 0.90, 0.76), h.z);
}
float3 ZsClouds(float3 sky, float3 d, float t, float cover, float3 lit, float3 dark)
{
	float z = max(d.z, 0.0);
	float2 p = d.xy / (z + 0.16) * 1.25 + t * float2(0.034, 0.016); // 4.21.34 เจ้าของ: ต้องเห็นว่าเมฆลอยจริง (เดิม 0.013 เหมือนภาพนิ่ง)
	float e = ZsFbm(p * 0.7 + 3.1 + float2(-t * 0.024, t * 0.028)); // ก้อนเมฆเปลี่ยนรูปไปด้วย ไม่ใช่เลื่อนทั้งแผ่น
	float n = ZsFbm(p + e * 0.6);
	float m = smoothstep(cover, cover + 0.26, n);
	float s = ZsFbm(p + float2(0.10, 0.07) + e * 0.6); // หนาไปทางแสงไหม = เงาในก้อนเมฆ
	float3 c = lerp(lit, dark, saturate((s - cover) * 2.1));
	return lerp(sky, c, m * smoothstep(0.01, 0.16, z) * 0.94);
})FX" R"FX(
float3 ZsAurora(float3 d, float t)
{
	// 4.21.30 เจ้าของ: ต้องเห็นว่าขยับ ไม่ใช่ภาพนิ่ง (4.21.25 ลดจนแทบมองไม่ออก) · 4.21.34 เร็วขึ้นราว 4 เท่า + ม่านพลิ้วไปกลับแบบผ้า (แกว่งในขอบเขต ไม่วิ่ง)
	// ม่านแสง: เส้นคดเคี้ยวบนฟ้า ไล่ขึ้นเป็นแถบตั้ง ล่างเขียวคม บนม่วงจาง
	float3 col = 0.0;
	float z = max(d.z, 0.03);
	[loop] for (int i = 0; i < 24; ++i) {
		float k = i / 23.0;
		float2 p = d.xy / (z + 0.05) * (0.90 + k * 0.55);
		float2 w = float2(ZsN(p * 0.55 + float2(t * 0.042, 3.0)), ZsN(p * 0.55 + float2(9.0, -t * 0.036))) - 0.5;
		float2 q = p + w * 2.6;
		q.x += 0.13 * sin(q.y * 2.3 + t * 0.60) + 0.05 * sin(q.y * 5.7 - t * 0.95); // พลิ้ว
		float r = abs(ZsN(float2(q.x * 0.75 + 4.0, q.y * 0.75 + t * 0.026)) - 0.5);
		float line0 = exp(-r * r * 900.0) + 0.16 * exp(-r * r * 60.0);
		float ray = 0.35 + 0.65 * ZsN(float2(q.x * 7.0 + q.y * 3.0, q.y * 5.0 + t * 0.42)); // ริ้วตั้ง ค่อย ๆ เปลี่ยน ไม่วิ่ง
		ray *= 0.55 + 0.90 * ZsN(p * 1.1 + float2(t * 0.26, -t * 0.18)); // แสงสว่างขึ้นแล้วจางเป็นช่วง ๆ ตามม่าน
		float on = smoothstep(0.32, 0.62, ZsN(p * 0.35 + 21.0 + t * 0.014)); // มีเป็นช่วง ไม่เต็มฟ้า
		float3 c = lerp(float3(0.10, 1.00, 0.45), float3(0.15, 0.75, 0.80), smoothstep(0.0, 0.45, k));
		c = lerp(c, float3(0.62, 0.20, 0.95), smoothstep(0.35, 1.0, k));
		col += c * line0 * ray * on * exp(-k * 2.2);
	}
	return col * 0.20 * smoothstep(0.07, 0.26, d.z);
}
// ดาวตก: ราว 8 วินาทีมีหนึ่งดวง
float3 ZsMeteor(float3 d, float t)
{
	float n = floor(t / 8.0), u = (t - n * 8.0 - 2.0) / 0.9;
	if (u <= 0.0 || u >= 1.0) return 0.0;
	float3 h = ZsH3(float3(n + 3.0, n * 1.7 + 5.0, 11.0));
	float3 a = normalize(float3(cos(h.x * 6.2832), sin(h.x * 6.2832), 0.55 + 0.6 * h.y));
	float3 b = normalize(cross(a, float3(0, 0, 1)) * (h.z > 0.5 ? 1.0 : -1.0) - float3(0, 0, 0.45)); b = normalize(b - a * dot(a, b));
	float x = dot(d, b), y = dot(d, cross(a, b)), head = u * 0.36;
	if (dot(d, a) < 0.0 || x > head) return 0.0;
	return float3(0.85, 0.93, 1.0) * smoothstep(0.0020, 0.0, abs(y)) * smoothstep(head - 0.15, head, x) * sin(u * 3.1416);
}
// ส่วนนุ่ม · w = เห็นดาวแค่ไหน (เมฆบัง)
float4 ZsSoft(float3 d, int st, float t, float add)
{
	float ra = t * 0.0090, cr = cos(ra), sr = sin(ra); // ดาวหมุนช้า ๆ ทั้งฟ้า
	float3 dr = float3(d.x * cr - d.y * sr, d.x * sr + d.y * cr, d.z);
	float3 res = 0.0; float vis = 1.0;
	float z = saturate(d.z), h = pow(1.0 - z, 4.0);
	if (st == 1) {
		float3 c = lerp(float3(0.010, 0.020, 0.055), float3(0.030, 0.085, 0.120), h);
		res = c * (1.0 - add) + ZsAurora(d, t);
	}
	else if (st == 2) {
		float3 c = lerp(float3(0.008, 0.010, 0.035), float3(0.045, 0.045, 0.105), h);
		float3 nrm = normalize(float3(0.62, -0.36, 0.70));
		float g = dot(dr, nrm);
		float2 p = float2(atan2(dot(dr, normalize(cross(nrm, float3(0, 0, 1)))), dot(dr, normalize(cross(nrm, cross(nrm, float3(0, 0, 1)))))) * 2.2, g * 5.0);
		p.x = abs(p.x); // ไม่ให้เห็นรอยต่อ
		float n = ZsFbm(p * 1.3 + 2.0 + float2(t * 0.036, -t * 0.024)), m = ZsFbm(p * 2.6 + 11.0 - float2(t * 0.042, t * 0.030));
		float band = exp(-g * g * 13.0);
		float3 neb = lerp(float3(0.16, 0.20, 0.52), float3(0.62, 0.30, 0.58), smoothstep(0.35, 0.65, n));
		neb = lerp(neb, float3(0.98, 0.82, 0.68), exp(-g * g * 70.0) * 0.45);
		c = c * (1.0 - add) + neb * band * smoothstep(0.22, 0.80, n) * (1.0 - 0.75 * smoothstep(0.48, 0.66, m) * exp(-g * g * 45.0)) * 0.85;
		res = c; vis = band;
	}
	else if (st == 3) {
		float3 c = lerp(float3(0.17, 0.18, 0.44), float3(0.80, 0.35, 0.46), smoothstep(0.60, 0.14, z));
		c = lerp(c, float3(1.00, 0.62, 0.30), smoothstep(0.22, 0.0, z));
		float sun = saturate(dot(d, normalize(float3(-0.95, 0.28, 0.05))));
		c += float3(1.0, 0.56, 0.22) * (pow(sun, 7.0) * 0.30 + pow(sun, 160.0) * 0.5 + smoothstep(0.99940, 0.99965, sun));
		res = ZsClouds(c, d, t, 0.46, float3(1.00, 0.56, 0.42), float3(0.42, 0.24, 0.44));
	}
	else if (st == 4) {
		float3 c = lerp(float3(0.62, 0.80, 0.95), float3(0.12, 0.36, 0.76), pow(z, 0.55));
		res = ZsClouds(c, d, t, 0.49, float3(1.00, 1.00, 1.00), float3(0.66, 0.73, 0.83));
	}
	else if (st == 5) {
		float3 c = lerp(float3(0.95, 0.16, 0.62), float3(0.22, 0.05, 0.42), smoothstep(0.0, 0.24, z));
		c = lerp(c, float3(0.030, 0.015, 0.120), smoothstep(0.16, 0.75, z));
		res = ZsClouds(c, d, t, 0.50, float3(0.62, 0.16, 0.70), float3(0.09, 0.04, 0.24));
		vis = ZsClouds(1.0, d, t, 0.50, 0.0, 0.0).x;
	}
	else {
	float3 c = lerp(float3(1.00, 0.80, 0.82), float3(0.60, 0.70, 0.98), pow(z, 0.6));
	res = ZsClouds(c, d, t, 0.45, float3(1.00, 0.95, 0.97), float3(0.84, 0.72, 0.92));
	}
	return float4(res, vis);
}
// ดาว/ดาวตก (เม็ดเล็ก ต้องเต็มความละเอียด)
float3 ZsPoints(float3 d, int st, float t, float vis)
{
	float ra = t * 0.0090, cr = cos(ra), sr = sin(ra); // ดาวหมุนช้า ๆ ทั้งฟ้า
	float3 dr = float3(d.x * cr - d.y * sr, d.x * sr + d.y * cr, d.z);
	if (st == 1) return ZsStars(dr, 62.0, 0.07, t) + ZsStars(dr, 120.0, 0.09, t) * 0.6 + ZsMeteor(d, t);
	if (st == 2) return ZsStars(dr, 62.0, 0.09, t) * 1.1 + ZsStars(dr, 130.0, 0.10 + 0.25 * vis, t) * 0.7 + ZsMeteor(d, t);
	if (st == 5) return ZsStars(dr, 110.0, 0.05, t) * smoothstep(0.1, 0.4, saturate(d.z)) * vis;
	return 0.0;
}

float3 ZsDir(float2 uv)
{
	float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	float3 r = float3(1, 0, 0), u = float3(0, -0.26, 0.966), f = float3(0, 0.966, 0.26);
	float2 k = float2(0.84 * BUFFER_WIDTH * BUFFER_RCP_HEIGHT / 1.7778, 0.47);
	if (ZsFwd.w > 0.5) { r = ZsRight.xyz; u = ZsUp.xyz; f = ZsFwd.xyz; k = float2(ZsRight.w, ZsUp.w); }
	return normalize(f + r * n.x * k.x + u * n.y * k.y);
}
// เวลาในเมืองจากฟ้าจริงของเกม: x ความสว่างของฟ้า ไหลตามช้า ๆ (~4 วินาที) · z เคยเห็นฟ้าแล้ว · ไม่เห็นฟ้า = จำค่าเดิม
float4 ZsClockPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 s = tex2Dlod(ZsCB, float4(0.5, 0.5, 0, 0)), a = tex2Dlod(ZsA, float4(0.5, 0.5, 0, 0));
	float n = 0.0, l = 0.0;
	[loop] for (int y = 0; y < 14; ++y) [loop] for (int x = 0; x < 24; ++x) {
		float2 p = float2((x + 0.5) / 24.0, (y + 0.5) / 14.0);
		if (ZsFar(tex2Dlod(ZsDepth, float4(p, 0, 0)).x, a.y) < 0.5 || ZsDir(p).z < 0.10) continue; // แถวขอบฟ้ามีแสงเมือง ไม่นับ
		float3 c = ZsOpt.z > 0.5 ? tex2Dlod(ZsPre, float4(p, 0, 0)).rgb : tex2Dlod(ZsS, float4(p, 0, 0)).rgb;
		n += 1.0; l += dot(c, float3(0.2126, 0.7152, 0.0722));
	}
	if (a.x > 0.5 && n > 5.5) {
		s.x = s.z < 0.5 ? l / n : lerp(s.x, l / n, 1.0 - exp(-clamp(ZsFt, 1.0, 100.0) / 4000.0));
		s.z = 1.0;
	}
	s.w = 1.0;
	return s;
}
float4 ZsClockCopyPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return tex2Dlod(ZsCA, float4(0.5, 0.5, 0, 0)); }
// x แบบที่ต้องวาดตอนนี้ · y เห็นแค่ไหน 0-1 · z ความสว่างฟ้าจริง · กลางวัน → เย็น (ฟ้าของเกมเอง) → กลางคืนค่อย ๆ โผล่
float3 ZsPick()
{
	if (ZsDay.x < 0.5) return float3(ZsOpt.x, 1.0, 0.5);
	float4 k = tex2Dlod(ZsCA, float4(0.5, 0.5, 0, 0));
	if (k.z < 0.5) return 0.0;
	return k.x > 0.23 ? float3(ZsDay.y, smoothstep(0.23, 0.42, k.x), k.x) : float3(ZsDay.z, 1.0 - smoothstep(0.07, 0.23, k.x), k.x);
}
float ZsTime() { float t = ZsTimer * 0.001; return t - floor(t / 7200.0) * 7200.0; }
float4 ZsHalfPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 s = tex2Dlod(ZsA, float4(0.5, 0.5, 0, 0));
	float3 pk = ZsPick();
	int st = int(pk.x + 0.5);
	if (s.x < 0.5 || st < 1 || pk.y <= 0.002) return 0.0;
	float2 px = float2(BUFFER_RCP_WIDTH, BUFFER_RCP_HEIGHT) * 3.0; // เผื่อขอบตึก ไม่ให้มีขอบดำ
	float m = 0.0;
	[loop] for (int y = -1; y <= 1; ++y) [loop] for (int x = -1; x <= 1; ++x) m += ZsFar(tex2Dlod(ZsDepth, float4(uv + px * float2(x, y), 0, 0)).x, s.y);
	if (m <= 0.0) return 0.0;
	return ZsSoft(ZsDir(uv), st, ZsTime(), ZsDay.x);
}
float4 ZsSkyPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 scene = tex2Dlod(ZsS, float4(uv, 0, 0));
	float4 s = tex2Dlod(ZsA, float4(0.5, 0.5, 0, 0));
	float3 pk = ZsPick();
	int st = int(pk.x + 0.5);
	if (s.x < 0.5 || st < 1 || pk.y <= 0.002) return scene; // ไม่มีระยะลึก = ไม่แตะภาพ
	float2 px = float2(BUFFER_RCP_WIDTH, BUFFER_RCP_HEIGHT) * 0.5;
	float m = 0.25 * (ZsFar(tex2Dlod(ZsDepth, float4(uv + px, 0, 0)).x, s.y) + ZsFar(tex2Dlod(ZsDepth, float4(uv - px, 0, 0)).x, s.y)
	                + ZsFar(tex2Dlod(ZsDepth, float4(uv + px * float2(1, -1), 0, 0)).x, s.y) + ZsFar(tex2Dlod(ZsDepth, float4(uv + px * float2(-1, 1), 0, 0)).x, s.y));
	if (m <= 0.0) return scene;
	if (ZsOpt.z > 0.5 && s.z < 0.6) m *= 1.0 - smoothstep(0.012, 0.045, ZsDiff(uv)); // HUD / แชท
	if (m <= 0.0) return scene;
	float3 d = ZsDir(uv); float t = ZsTime();
	float4 sf = tex2Dlod(ZsHalf, float4(uv, 0, 0));
	float3 c = sf.rgb + ZsPoints(d, st, t, sf.w) * (ZsDay.x > 0.5 ? 0.7 : 1.0);
	if (ZsDay.x > 0.5) {
		float g = dot(scene.rgb, float3(0.2126, 0.7152, 0.0722)), k = m * pk.y * saturate(ZsOpt.y);
		if (st < 3) { // แสงออโรร่า/ดาว เติมลงบนฟ้าของเกม อยู่หลังเมฆของเกม
			c *= 1.0 - 0.80 * smoothstep(0.12, 0.40, g);
			c = c / (1.0 + max(0.0, max(c.r, max(c.g, c.b)) - 0.8));
			c = 1.0 - (1.0 - scene.rgb) * (1.0 - saturate(c) * k);
			return float4(saturate(c + (ZsH2(pos.xy) - 0.5) / 255.0), scene.a);
		}
		if (st != 5) c *= lerp(1.0, clamp(pk.z / 0.55, 0.45, 1.05), 0.7); // สว่างเท่าฟ้าจริงตอนนั้น เย็นแล้วหรี่ลงเอง
		m *= pk.y * lerp(0.40, 1.0, smoothstep(0.0, 0.16, d.z)); // แถวขอบฟ้าปนกับหมอกของเกม ไม่เห็นรอยตัด
	}
	c = c / (1.0 + max(0.0, max(c.r, max(c.g, c.b)) - 0.8)); // ไม่ขาวโพลน
	c += (ZsH2(pos.xy) - 0.5) / 255.0; // ไม่เป็นแถบสี
	return float4(lerp(scene.rgb, saturate(c), m * saturate(ZsOpt.y)), scene.a);
}

technique ZanSky < ui_label = "Zan Sky (Zan Booster)"; >
{
	pass { VertexShader = ZsVS; PixelShader = ZsStatePS; RenderTarget = ZsStateA; }
	pass { VertexShader = ZsVS; PixelShader = ZsCopyPS; RenderTarget = ZsStateB; }
	pass { VertexShader = ZsVS; PixelShader = ZsClockPS; RenderTarget = ZsClockA; }
	pass { VertexShader = ZsVS; PixelShader = ZsClockCopyPS; RenderTarget = ZsClockB; }
	pass { VertexShader = ZsVS; PixelShader = ZsHalfPS; RenderTarget = ZsHalfT; }
	pass { VertexShader = ZsVS; PixelShader = ZsSkyPS; }
}
)FX";
}
