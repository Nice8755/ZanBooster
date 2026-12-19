#pragma once
// 4.21.15 ของร่วงบนจอ (เจ้าของสั่งเอง: กลีบซากุระร่วงแบบในคลิป) · เอฟเฟกต์ ReShade ที่ตัวเสริมเขียนลงเครื่องเอง
// ไม่แตะเกม วาดทับภาพตอนจบเฟรมเหมือน ZanGrade · 3 แบบ = 3 technique (ค่าคงที่ ใช้ได้ทั้งโหมด Performance)
// กลางจอจางลง (ไม่บังเป้า/ตัวละคร) · สีของร่วงตามแสงรอบ ๆ (กลางคืนไม่เรืองแสง)
// ตัวเสริมเปิด/ปิดเองด้วย set_technique_state ตาม [ZAN] Petal (petal_apply)
namespace zpetal {
constexpr const char *FILE_NAME = "ZanPetals.fx";
constexpr const char *TECH[3] = { "ZanSakura", "ZanMaple", "ZanSnow" };
constexpr const char *SRC = R"FX(// ZanPetals.fx - Zan Booster (ตัวเสริม Zan เขียนไฟล์นี้เอง แก้แล้วจะถูกเขียนทับ)
uniform float ZpTimer < source = "timer"; >;
texture ZpBack : COLOR;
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

float4 ZpPetals(float4 pos, float2 uv, int kind)
{
	float3 scene = tex2D(ZpS, uv).rgb;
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

float4 ZpSakuraPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 0); }
float4 ZpMaplePS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 1); }
float4 ZpSnowPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ZpPetals(pos, uv, 2); }

technique ZanSakura < ui_label = "Zan Sakura (Zan Booster)"; > { pass { VertexShader = ZpVS; PixelShader = ZpSakuraPS; } }
technique ZanMaple < ui_label = "Zan Maple (Zan Booster)"; > { pass { VertexShader = ZpVS; PixelShader = ZpMaplePS; } }
technique ZanSnow < ui_label = "Zan Snow (Zan Booster)"; > { pass { VertexShader = ZpVS; PixelShader = ZpSnowPS; } }
)FX";
}
