#pragma once
// 4.21.15 ของร่วงบนจอ (เจ้าของสั่งเอง: กลีบซากุระร่วงแบบในคลิป) · เอฟเฟกต์ ReShade ที่ตัวเสริมเขียนลงเครื่องเอง
// ไม่แตะเกม วาดทับภาพตอนจบเฟรมเหมือน ZanGrade · 3 แบบ = 3 technique (ค่าคงที่ ใช้ได้ทั้งโหมด Performance)
// 4.21.30 เจ้าของ: ต้องตกลงพื้นจริง → ของร่วงอยู่ในโลกจริง (เมตร) ไม่ติดจอ: ตกตามแรงโน้มถ่วง หยุดบนพื้น/หลังคารถ/ฟุตปาธ (หาจากระยะลึก) นอนราบแล้วค่อยจางหาย ของบังได้
// ต้องรู้ทิศ+ตำแหน่งกล้อง (cam_parse) และระยะลึก · ไม่รู้ = แบบเดิมที่ลอยบนจอ (ZpPetals)
// แบบเดิม: กลางจอจางลง (ไม่บังเป้า/ตัวละคร) · สีของร่วงตามแสงรอบ ๆ (กลางคืนไม่เรืองแสง)
// ตัวเสริมเปิด/ปิดเองด้วย set_technique_state ตาม [ZAN] Petal (petal_apply)
namespace zpetal {
constexpr const char *FILE_NAME = "ZanPetals.fx";
constexpr const char *TECH[3] = { "ZanSakura", "ZanMaple", "ZanSnow" };
constexpr const char *SRC = R"FX(// ZanPetals.fx - Zan Booster (ตัวเสริม Zan เขียนไฟล์นี้เอง แก้แล้วจะถูกเขียนทับ)
uniform float ZpTimer < source = "timer"; >;
uniform float4 ZpRight < source = "zan_right"; >;
uniform float4 ZpUp < source = "zan_up"; >;
uniform float4 ZpFwd < source = "zan_fwd"; >;
uniform float4 ZpPos < source = "zan_pos"; >;  // xyz กล้อง (เมตร) · w 1 = ใช้ได้
uniform float4 ZpProj < source = "zan_proj"; >; // x A · y B (ระยะลึก = A + B / เมตร) · z 1 = มีภาพก่อน HUD
texture ZpBack : COLOR;
texture ZpDepthT : DEPTH;
texture ZpPreT : ZANSKYPRE;
texture ZpFinT : ZANSKYFIN;
texture ZpStateT { Width = 1; Height = 1; Format = R32F; };
sampler ZpDepth { Texture = ZpDepthT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZpPre { Texture = ZpPreT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZpFin { Texture = ZpFinT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZpState { Texture = ZpStateT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZpS { Texture = ZpBack; };

void ZpVS(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
	uv.x = (id == 2) ? 2.0 : 0.0;
	uv.y = (id == 1) ? 2.0 : 0.0;
	pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float3 ZpHash(float2 p)
{
	float3 q = float3(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)), dot(p, float2(419.2, 371.9)));
	return frac(sin(q) * 43758.5453);
}

// kind 0 ซากุระ · 1 ใบไม้แดง/ส้ม · 2 หิมะ
// 4.21.17 สมจริงขึ้น: ลมกระโชกเป็นช่วง ๆ · กลีบพลิกแล้วด้านหลังมืดกว่า · สีโคนกลีบเข้มกว่าปลาย · ใบเมเปิลมีเส้นกลางใบ · แต่ละชิ้นสีไม่เท่ากัน
float4 ZpLayer(float2 uv, float asp, float cells, float speed, float dens, float soft, float t, float seed, int kind)
{
	float2 p = float2(uv.x * asp, uv.y) * cells;
	// 4.21.25 ลมพัดทางเดียว แรงบ้างเบาบ้าง (เดิมเอาแรงลมคูณเวลา ยิ่งเล่นนานยิ่งเหวี่ยงซ้ายขวาแรง)
	float wind = t * 0.050 + 0.10 * sin(t * 0.21 + seed) + 0.030 * sin(t * 0.53 + seed * 2.0); // ลมแรงขึ้นลงเป็นช่วง
	p.y -= t * speed * cells;
	p.x -= wind * cells * (kind == 2 ? 0.5 : 1.0);
	float2 cell = floor(p);
	float3 h = ZpHash(cell + seed * 17.0);
	if (h.x > dens) return float4(0.0, 0.0, 0.0, 0.0);
	float2 q = frac(p) - 0.5 - (h.yz - 0.5) * 0.26;
	float fw = t * (0.75 + h.z * 0.75) + h.y * 20.0; // จังหวะร่อนของแต่ละชิ้น ไม่พร้อมกัน
	q.x -= sin(fw) * 0.10; q.y += cos(fw * 2.0) * 0.035; // ร่อนซ้ายขวาเบา ๆ แบบใบไม้
	float a = h.y * 6.2832 + t * (0.22 + h.z * 0.45) * (h.x > dens * 0.5 ? 1.0 : -1.0) + cos(fw) * 0.55; // เอียงตามจังหวะร่อน
	float s, c; sincos(a, s, c);
	q = float2(c * q.x - s * q.y, s * q.x + c * q.y);
	float fc = cos(t * (0.7 + h.z * 0.9) + h.y * 9.0);
	float flip = 0.30 + 0.70 * abs(fc); // พลิกกลางอากาศ
	float side = fc > 0.0 ? 1.0 : 0.80;  // ด้านหลังกลีบ/ใบมืดกว่า
	float r = 0.19 + h.z * 0.07;
	float d, shade;
	float3 col;
	if (kind == 2) {
		d = length(q) / (r * (0.40 + 0.25 * h.y));
		shade = 1.0;
		col = float3(0.95, 0.97, 1.0);
	} else if (kind == 1) {
		float2 e = q / float2(r * 0.95, r * 0.70 * flip);
		float ang = atan2(e.y, e.x);
		d = length(e) / (0.78 + 0.22 * abs(cos(ang * 2.5))); // ใบห้าแฉก
		float vein = 1.0 - 0.28 * (1.0 - smoothstep(0.0, 0.07, abs(e.x))) * step(-0.9, e.y); // เส้นกลางใบ
		shade = (0.72 + 0.28 * saturate(1.0 - length(e))) * vein * side;
		float3 c0 = lerp(float3(0.78, 0.14, 0.06), float3(0.96, 0.46, 0.10), h.y);
		col = lerp(c0, float3(0.92, 0.70, 0.18), saturate(h.z * 1.3 - 0.6)) * lerp(1.0, 0.72, smoothstep(0.55, 1.0, d)) * shade; // ขอบใบคล้ำ
	} else {
		float2 e = q / float2(r * 0.50, r * flip);
		e.y += 0.05;
		d = length(float2(e.x * (1.0 + 0.35 * e.y), e.y)) + max(0.0, 0.35 - abs(e.x) * 2.0) * smoothstep(0.6, 1.0, e.y) * 1.4; // รอยเว้าปลายกลีบ
		shade = (0.84 + 0.16 * smoothstep(1.0, -0.8, e.y)) * side;
		float3 tip = lerp(float3(1.0, 0.86, 0.90), float3(1.0, 0.93, 0.95), h.z);
		float3 base = lerp(float3(0.95, 0.52, 0.68), float3(0.98, 0.64, 0.76), h.y);
		col = lerp(base, tip, smoothstep(-0.9, 0.5, e.y)) * shade; // โคนกลีบชมพูเข้ม ปลายกลีบขาวอมชมพู
	}
	float al = saturate((1.0 - d) / max(soft, 0.02));
	if (kind == 2) al *= al; // เกล็ดหิมะขอบนุ่ม
	return float4(col, al);
}

// ---- ของร่วงในโลกจริง ----
float ZpDist(float2 uv) { return 1.0 / max((tex2Dlod(ZpDepth, float4(uv, 0, 0)).x - ZpProj.x) / ZpProj.y, 0.00001); } // เมตร
bool Zp3D() { return ZpFwd.w > 0.5 && ZpPos.w > 0.5 && tex2Dlod(ZpState, float4(0.5, 0.5, 0, 0)).x > 0.5; }
// มีระยะลึกจริงไหม (หน้าโหลด/เมนู = ไม่มี)
float ZpStatePS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float n = 0.0;
	[loop] for (int y = 0; y < 8; ++y) [loop] for (int x = 0; x < 14; ++x) n += step(ZpDist(float2((x + 0.5) / 14.0, (y + 0.5) / 8.0)), 2000.0);
	return n > 5.0 ? 1.0 : 0.0;
}
float3 ZpView(float3 p) { float3 d = p - ZpPos.xyz; return float3(dot(d, ZpRight.xyz) / ZpRight.w, dot(d, ZpUp.xyz) / ZpUp.w, dot(d, ZpFwd.xyz)); }
// บวก = จุดนี้อยู่หลังผิวที่เห็นบนจอ (เมตร) · -1000 = นอกจอ
float ZpBehind(float3 p)
{
	float3 v = ZpView(p);
	if (v.z < 0.3) return -1000.0;
	float2 u = v.xy / v.z * float2(0.5, -0.5) + 0.5;
	if (any(u < 0.0) || any(u > 1.0)) return -1000.0;
	return v.z - ZpDist(u);
}
// ชิ้นที่ n: ตกตามเส้นทางในโลก ชนผิวแรกที่เห็น = หยุดตรงนั้น
void ZpFall(uint id, int kind, int total, out float4 pos, out float2 q, out float4 col)
{
	pos = float4(0, 0, -1, 1); q = 0.0; col = 0.0;
	if (!Zp3D()) return;
	uint n = id / 6, c = id % 6;
	float fn = float(n);
	bool nr = n < uint(total) / 3;
	float L = nr ? 14.0 : 44.0, H = 16.0;
	float t = ZpTimer * 0.001; t -= floor(t / 7200.0) * 7200.0;
	float3 h0 = ZpHash(float2(fn * 0.37 + 1.0, fn * 0.0131 + 3.0));
	float v = (kind == 0 ? 0.95 : kind == 1 ? 1.25 : 1.15) * (0.80 + 0.40 * h0.x);
	float raw = h0.y * H - v * t, top = ZpPos.z + 7.0;
	float k = floor((top - raw) / H);
	raw += k * H; // อยู่ช่วง 9 เมตรใต้กล้อง ถึง 7 เมตรเหนือกล้อง
	k -= floor(k / 512.0) * 512.0;
	float3 h = ZpHash(float2(fn * 0.171 + k * 1.7, fn * 0.0277 + k * 0.31 + 9.0));
	float2 D = -float2(0.80, 0.36) * (kind == 2 ? 0.22 : 0.30) * (0.7 + 0.6 * h.z); // ลมพัดเฉียงทางเดียว
	float2 b = h.xy * L + D * ZpPos.z;
	b = h.xy * L + L * floor((ZpPos.xy - b) / L + 0.5); // กล่องรอบกล้อง
	float2 rel = b + D * raw - ZpPos.xy;
	float edge = 1.0 - smoothstep(0.36, 0.49, max(abs(rel.x), abs(rel.y)) / L);
	if (edge <= 0.0 || dot(float3(rel, raw - ZpPos.z), ZpFwd.xyz) < -9.0) return;
	// หาพื้น: ไล่ตามเส้นทางจากบนลงมาถึงจุดที่ควรอยู่ตอนนี้
	float zc = raw, air = 1.0, z0 = ZpPos.z + 3.2, z1 = raw - 0.5;
	if (z0 > z1) {
		float dz = (z0 - z1) / 16.0, pz = z0, pb = ZpBehind(float3(b + D * z0, z0));
		[loop] for (int i = 1; i <= 16; ++i) {
			float cz = z0 - dz * i, cb = ZpBehind(float3(b + D * cz, cz));
			if (pb > -999.0 && pb <= 0.0 && cb > 0.0) {
				float hi = pz, lo = cz;
				[loop] for (int j = 0; j < 6; ++j) { float m = (hi + lo) * 0.5; if (ZpBehind(float3(b + D * m, m)) > 0.0) lo = m; else hi = m; }
				if (ZpBehind(float3(b + D * lo, lo)) < 0.25) { zc = max(raw, hi + 0.015); air = smoothstep(0.0, 0.5, raw - hi); break; } // ชนผิวจริง ไม่ใช่แค่ผ่านหลังของ
			}
			pz = cz; pb = cb;
		}
	}
	float3 p = float3(b + D * zc, zc);
	float ph = h.x * 40.0 + h.z * 9.0;
	if (kind != 2) p.xy += air * float2(sin(t * (1.1 + h.y) + ph), cos(t * (0.9 + h.z) + ph * 1.3)) * 0.16; // ร่อนซ้ายขวา
	p.xy += air * float2(0.80, 0.36) * (0.30 * sin(t * 0.43 + p.x * 0.05) + 0.12 * sin(t * 1.10 + h.y * 3.0)); // ลมกระโชก
	// หมุน/พลิกตามระยะที่ตก → พอหยุด ก็หยุดหมุน แล้วนอนราบ
	float yaw = h.y * 6.2832 + zc * (h.z - 0.5) * 5.0, tl = air * (1.15 * sin(zc * (2.2 + h.x * 1.6) + ph) + 0.45 * sin(zc * 5.3 + ph)) + (1.0 - air) * (h.z - 0.5) * 0.35;
	float3 e1 = float3(cos(yaw), sin(yaw), 0.0), e2 = float3(-sin(yaw) * cos(tl), cos(yaw) * cos(tl), sin(tl));
	float r = kind == 0 ? lerp(0.028, 0.042, h.z) : kind == 1 ? lerp(0.050, 0.080, h.z) : lerp(0.012, 0.022, h.z);
	if (kind == 2) { e1 = ZpRight.xyz; e2 = lerp(cross(float3(0, 0, 1), e1), ZpUp.xyz, air); }
	float3 vc = ZpView(p);
	if (vc.z < 0.35) return;
	float mn = 1.1 * 2.0 * BUFFER_RCP_HEIGHT * vc.z * abs(ZpUp.w), a = 1.0; // เล็กกว่าจุดบนจอ = ขยายแล้วจางแทน ไม่ให้วิบวับ
	if (r < mn) { a = max(r * r / (mn * mn), 0.25); r = mn; }
	q = float2(c == 1 || c == 2 || c == 4 ? 1.0 : -1.0, c == 2 || c == 4 || c == 5 ? 1.0 : -1.0);
	float3 w = p + (e1 * q.x + e2 * q.y) * r;
	if (air < 0.5 && kind != 2) w.z += 0.012 * q.y * q.y;
	float3 vw = ZpView(w);
	pos = float4(vw.xy, 0.0, vw.z);
	a *= edge * smoothstep(0.35, 1.1, vc.z) * smoothstep(-9.0, -7.6, raw - ZpPos.z) * (1.0 - smoothstep(5.8, 7.0, raw - ZpPos.z));
	// แสงรอบ ๆ จุดนั้น
	float2 su = saturate(vc.xy / vc.z * float2(0.5, -0.5) + 0.5);
	float3 amb = 0.0;
	[loop] for (int g = 0; g < 4; ++g) amb += tex2Dlod(ZpS, float4(su + float2(g < 2 ? 0.02 : -0.02, g % 2 ? 0.03 : -0.03), 0, 0)).rgb * 0.25;
	float lum = dot(amb, float3(0.299, 0.587, 0.114));
	float3 tint = lerp(float3(1, 1, 1), amb / max(lum, 0.03), 0.22) * (0.16 + 0.95 * sqrt(saturate(lum * 1.2)));
	float nl = 0.78 + 0.22 * abs(cos(tl)); // เอียงรับแสงต่างกัน
	float3 cc = kind == 2 ? float3(0.95, 0.97, 1.0) : kind == 1 ? lerp(lerp(float3(0.70, 0.12, 0.05), float3(0.92, 0.42, 0.09), h.y), float3(0.88, 0.66, 0.17), saturate(h.z * 1.3 - 0.6))
	          : lerp(float3(0.97, 0.66, 0.77), float3(1.0, 0.84, 0.89), h.y);
	col = float4(saturate(cc * tint * nl), a);
}
float4 ZpDraw(float4 pos, float2 q, float z, float4 col, int kind)
{
	float2 uv = pos.xy * float2(BUFFER_RCP_WIDTH, BUFFER_RCP_HEIGHT);
	float d, s = 1.0;
	if (kind == 2) d = length(q);
	else if (kind == 1) { d = length(q) / (0.70 + 0.30 * abs(cos(atan2(q.y, q.x) * 2.5))); s = 1.0 - 0.30 * (1.0 - smoothstep(0.0, 0.10, abs(q.x))); s *= lerp(1.0, 0.75, smoothstep(0.5, 1.0, d)); }
	else { d = length(float2(q.x * (1.45 - 0.25 * q.y), q.y)) + max(0.0, 0.30 - abs(q.x) * 1.6) * smoothstep(0.55, 1.0, q.y) * 1.4; s = lerp(0.80, 1.06, smoothstep(-0.9, 0.4, q.y)); }
	float fw = max(fwidth(d), 0.02);
	float a = col.a * (kind == 2 ? saturate(1.0 - d) * 1.4 : saturate((1.0 - d) / fw + 0.5));
	if (a <= 0.004 || ZpDist(uv) < z - 0.03 - 0.012 * z) discard; // มีของบังอยู่
	if (ZpProj.z > 0.5) { float3 e = abs(tex2Dlod(ZpPre, float4(uv, 0, 0)).rgb - tex2Dlod(ZpFin, float4(uv, 0, 0)).rgb); a *= 1.0 - smoothstep(0.012, 0.045, max(e.r, max(e.g, e.b))); } // ไม่ทับ HUD
	return float4(saturate(col.rgb * s), saturate(a));
}

)FX" R"FX(float4 ZpPetals(float4 pos, float2 uv, int kind)
{
	float3 scene = tex2Dlod(ZpS, float4(uv, 0, 0)).rgb;
	if (Zp3D()) return float4(scene, 1.0);
	float t = ZpTimer * 0.001; t -= floor(t / 7200.0) * 7200.0;
	float asp = BUFFER_WIDTH * BUFFER_RCP_HEIGHT;
	// แสงรอบ ๆ (ของร่วงไม่สว่างกว่าฉาก)
	float3 amb = tex2Dlod(ZpS, float4(uv + float2(0.04, 0.03), 0, 4)).rgb + tex2Dlod(ZpS, float4(uv - float2(0.04, 0.03), 0, 4)).rgb
	           + tex2Dlod(ZpS, float4(uv + float2(-0.04, 0.03), 0, 4)).rgb + tex2Dlod(ZpS, float4(uv + float2(0.04, -0.03), 0, 4)).rgb;
	amb *= 0.25;
	float lum = dot(amb, float3(0.299, 0.587, 0.114));
	float lit = 0.30 + 0.85 * sqrt(saturate(lum * 1.4));
	float3 tint = lerp(float3(1.0, 1.0, 1.0), amb / max(lum, 0.02), 0.15); // สีแสงของฉาก (แดดเย็นส้ม ไฟเมืองเหลือง)
	// กลางจอจาง (ไม่บังเป้า)
	float2 cd = (uv - 0.5) * float2(asp, 1.0);
	float mid = lerp(0.25, 1.0, smoothstep(0.12, 0.42, length(cd)));
	float speed = kind == 2 ? 0.045 : 0.06;
	float dens = kind == 2 ? 0.30 : 0.13;
	float3 outc = scene;
	[unroll] for (int i = 3; i >= 0; --i) { // ไกลก่อน ใกล้ทับ
		float k = float(i);
		float cells = 2.6 + k * 2.6;
		float4 l = ZpLayer(uv, asp, cells, speed * (1.0 - k * 0.15), dens, 0.10 + (3.0 - k) * 0.08, t, k + 1.0, kind);
		float a = l.a * mid * (0.95 - k * 0.10);
		float3 c = l.rgb * lit * saturate(tint);
		c = lerp(c, amb, k * 0.05);                              // ชิ้นที่ไกลกลืนกับฉาก (มีอากาศคั่น)
		if (kind != 1) c = lerp(c, c * (0.80 + 0.5 * scene), 0.12); // กลีบบาง แสงด้านหลังทะลุนิด ๆ
		outc = lerp(outc, c, a);
	}
	return float4(outc, 1.0);
}

void ZpVS0(in uint id : SV_VertexID, out float4 pos : SV_Position, out float3 q : TEXCOORD0, out float4 col : TEXCOORD1) { float2 e; ZpFall(id, 0, 3600, pos, e, col); q = float3(e, pos.w); }
void ZpVS1(in uint id : SV_VertexID, out float4 pos : SV_Position, out float3 q : TEXCOORD0, out float4 col : TEXCOORD1) { float2 e; ZpFall(id, 1, 2000, pos, e, col); q = float3(e, pos.w); }
void ZpVS2(in uint id : SV_VertexID, out float4 pos : SV_Position, out float3 q : TEXCOORD0, out float4 col : TEXCOORD1) { float2 e; ZpFall(id, 2, 7000, pos, e, col); q = float3(e, pos.w); }
float4 ZpPS0(float4 pos : SV_Position, float3 q : TEXCOORD0, float4 col : TEXCOORD1) : SV_Target { return ZpDraw(pos, q.xy, q.z, col, 0); }
float4 ZpPS1(float4 pos : SV_Position, float3 q : TEXCOORD0, float4 col : TEXCOORD1) : SV_Target { return ZpDraw(pos, q.xy, q.z, col, 1); }
float4 ZpPS2(float4 pos : SV_Position, float3 q : TEXCOORD0, float4 col : TEXCOORD1) : SV_Target { return ZpDraw(pos, q.xy, q.z, col, 2); }

float4 ZpSakuraPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 0); }
float4 ZpMaplePS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 1); }
float4 ZpSnowPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 2); }

technique ZanSakura < ui_label = "Zan Sakura (Zan Booster)"; > 
{
	pass { VertexShader = ZpVS; PixelShader = ZpStatePS; RenderTarget = ZpStateT; }
	pass { VertexShader = ZpVS; PixelShader = ZpSakuraPS; }
	pass { VertexCount = 21600; PrimitiveTopology = TRIANGLELIST; VertexShader = ZpVS0; PixelShader = ZpPS0; BlendEnable = true; SrcBlend = SRCALPHA; DestBlend = INVSRCALPHA; }
}
technique ZanMaple < ui_label = "Zan Maple (Zan Booster)"; > 
{
	pass { VertexShader = ZpVS; PixelShader = ZpStatePS; RenderTarget = ZpStateT; }
	pass { VertexShader = ZpVS; PixelShader = ZpMaplePS; }
	pass { VertexCount = 12000; PrimitiveTopology = TRIANGLELIST; VertexShader = ZpVS1; PixelShader = ZpPS1; BlendEnable = true; SrcBlend = SRCALPHA; DestBlend = INVSRCALPHA; }
}
technique ZanSnow < ui_label = "Zan Snow (Zan Booster)"; > 
{
	pass { VertexShader = ZpVS; PixelShader = ZpStatePS; RenderTarget = ZpStateT; }
	pass { VertexShader = ZpVS; PixelShader = ZpSnowPS; }
	pass { VertexCount = 42000; PrimitiveTopology = TRIANGLELIST; VertexShader = ZpVS2; PixelShader = ZpPS2; BlendEnable = true; SrcBlend = SRCALPHA; DestBlend = INVSRCALPHA; }
}
)FX";
}
