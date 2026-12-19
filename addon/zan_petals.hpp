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
float4 ZpLayer(float2 uv, float asp, float cells, float speed, float dens, float soft, float t, float seed, int kind)
{
	float2 p = float2(uv.x * asp, uv.y) * cells;
	p.y -= t * speed * cells;
	p.x += sin(p.y * 0.35 + t * 0.7 + seed * 3.1) * 0.55 + t * 0.06 * cells;
	float2 cell = floor(p);
	float3 h = ZpHash(cell + seed * 17.0);
	if (h.x > dens) return float4(0.0, 0.0, 0.0, 0.0);
	float2 q = frac(p) - 0.5 - (h.yz - 0.5) * 0.42;
	float a = h.y * 6.2832 + t * (0.8 + h.z * 1.6) * (h.x > dens * 0.5 ? 1.0 : -1.0);
	float s, c; sincos(a, s, c);
	q = float2(c * q.x - s * q.y, s * q.x + c * q.y);
	float flip = 0.35 + 0.65 * abs(cos(t * (1.3 + h.z * 1.7) + h.y * 9.0)); // พลิกกลางอากาศ
	float r = 0.19 + h.z * 0.07;
	float d, shade;
	float3 col;
	if (kind == 2) {
		d = length(q) / (r * 0.55);
		shade = 1.0;
		col = float3(0.96, 0.97, 1.0);
	} else if (kind == 1) {
		float2 e = q / float2(r * 0.95, r * 0.70 * flip);
		float ang = atan2(e.y, e.x);
		d = length(e) / (0.78 + 0.22 * abs(cos(ang * 2.5))); // ใบห้าแฉก
		shade = 0.75 + 0.25 * saturate(1.0 - length(e));
		col = lerp(float3(0.86, 0.20, 0.08), float3(0.98, 0.55, 0.12), h.y);
	} else {
		float2 e = q / float2(r * 0.50, r * flip);
		e.y += 0.05;
		d = length(float2(e.x * (1.0 + 0.35 * e.y), e.y)) + max(0.0, 0.35 - abs(e.x) * 2.0) * smoothstep(0.6, 1.0, e.y) * 1.4; // รอยเว้าปลายกลีบ
		shade = 0.82 + 0.18 * smoothstep(1.0, -0.8, e.y);
		col = lerp(float3(1.0, 0.70, 0.80), float3(1.0, 0.86, 0.90), h.z) * shade;
	}
	float al = saturate((1.0 - d) / max(soft, 0.02));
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
	float lum = dot(amb * 0.25, float3(0.299, 0.587, 0.114));
	float lit = 0.30 + 0.85 * sqrt(saturate(lum * 1.4));
	// กลางจอจาง (ไม่บังเป้า)
	float2 cd = (uv - 0.5) * float2(asp, 1.0);
	float mid = lerp(0.25, 1.0, smoothstep(0.12, 0.42, length(cd)));
	float speed = kind == 2 ? 0.045 : 0.06;
	float dens = kind == 2 ? 0.30 : 0.13;
	float3 outc = scene;
	[unroll] for (int i = 0; i < 4; ++i) {
		float k = float(i);
		float cells = 2.6 + k * 2.6;
		float4 l = ZpLayer(uv, asp, cells, speed * (1.0 - k * 0.15), dens, 0.10 + (3.0 - k) * 0.08, t, k + 1.0, kind);
		float a = l.a * mid * (0.95 - k * 0.12);
		outc = lerp(outc, l.rgb * lit, a);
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
