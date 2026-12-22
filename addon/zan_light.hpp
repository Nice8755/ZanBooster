#pragma once
// 4.21.27 แสงไฟถนนเปลี่ยนสีตามหลอด (เจ้าของสั่ง) · เอฟเฟกต์ ReShade ที่ตัวเสริมเขียนเอง ไม่แตะแสงของเกม
// 4.21.30 ภาพเจ้าของ: รถ เสื้อ ตึก ป้าย แดงไปหมด → ย้อมเฉพาะแสงที่ตกบนพื้นเท่านั้น (ดูทิศผิวจากระยะลึก + ของที่สูงกว่าพื้นรอบ ๆ ไม่นับ) ตัวหลอดเปลี่ยนด้วยรูปอยู่แล้ว
// ไม่รู้ระยะลึกหรือทิศกล้อง = ไม่ทำอะไร
// 4.21.33 ภาพเจ้าของ: วงแดงกลางจอตอนตาย + สีกะพริบ + เงาคนละสี (กลางวันแสก ๆ) → เดิมดูกลางคืนจากความสว่างรวมของจอ
// ถนนดำ/ในเงา/จอตอนตายทำให้มืดเอง = นึกว่ากลางคืน → ดูจากท้องฟ้าจริงเท่านั้น (ZlNight) ยังไม่เห็นฟ้า = ไม่ทำอะไร
// หน้าจอของเซิร์ฟบังเกินหนึ่งในสาม หรือไม่มีภาพก่อน HUD = ปิดทันที แล้วค่อย ๆ กลับมา (กันกะพริบ)
// uniform ห้ามมีค่าเริ่มต้น (โหมด Performance จะกลายเป็นค่าคงที่)
namespace zlight {
constexpr const char *FILE_NAME = "ZanLight.fx";
constexpr const char *TECH = "ZanLight";
constexpr const char *SRC = R"FX(// ZanLight.fx - Zan Booster (ตัวเสริม Zan เขียนไฟล์นี้เอง แก้แล้วจะถูกเขียนทับ)
uniform float4 ZlRight < source = "zan_right"; >;
uniform float4 ZlUp < source = "zan_up"; >;
uniform float4 ZlFwd < source = "zan_fwd"; >;
uniform float4 ZlLamp < source = "zan_lamp"; >; // rgb สีไฟ · w ความแรง
uniform float4 ZlOpt < source = "zan_lopt"; >;  // z 1 = มีภาพก่อน HUD
uniform float ZlFt < source = "frametime"; >;
texture ZlBack : COLOR;
texture ZlDepthT : DEPTH;
texture ZlPreT : ZANSKYPRE;
texture ZlFinT : ZANSKYFIN;
texture ZlStateA { Width = 1; Height = 1; Format = RGBA32F; };
texture ZlStateB { Width = 1; Height = 1; Format = RGBA32F; };
texture ZlNightA { Width = 1; Height = 1; Format = RGBA32F; };
texture ZlNightB { Width = 1; Height = 1; Format = RGBA32F; };
sampler ZlS { Texture = ZlBack; };
sampler ZlDepth { Texture = ZlDepthT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlPre { Texture = ZlPreT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlFin { Texture = ZlFinT; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlA { Texture = ZlStateA; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlB { Texture = ZlStateB; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlNA { Texture = ZlNightA; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };
sampler ZlNB { Texture = ZlNightB; MagFilter = POINT; MinFilter = POINT; MipFilter = POINT; };

void ZlVS(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
	uv.x = (id == 2) ? 2.0 : 0.0;
	uv.y = (id == 1) ? 2.0 : 0.0;
	pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float ZlDiff(float2 uv)
{
	float3 d = abs(tex2Dlod(ZlPre, float4(uv, 0, 0)).rgb - tex2Dlod(ZlFin, float4(uv, 0, 0)).rgb);
	return max(d.r, max(d.g, d.b));
}
// x ความสว่างเฉลี่ยของฉาก (ไหลตามช้า ๆ ไม่ให้สีกะพริบตอนหันกล้อง) · y ระยะกลับด้าน · z เห็นระยะลึก · w เริ่มแล้ว
float4 ZlStatePS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 s = tex2Dlod(ZlB, float4(0.5, 0.5, 0, 0));
	float n0 = 0.0, n1 = 0.0, nm = 0.0, l = 0.0;
	[loop] for (int y = 0; y < 14; ++y) [loop] for (int x = 0; x < 24; ++x) {
		float2 p = float2((x + 0.5) / 24.0, (y + 0.5) / 14.0);
		float d = tex2Dlod(ZlDepth, float4(p, 0, 0)).x;
		if (d <= 0.0000015) n0 += 1.0; else if (d >= 0.9999985) n1 += 1.0; else nm += 1.0;
		l += dot(tex2Dlod(ZlS, float4(p, 0, 0)).rgb, float3(0.2126, 0.7152, 0.0722));
	}
	l /= 336.0;
	float k = 1.0 - exp(-clamp(ZlFt, 1.0, 100.0) / 2500.0);
	s.x = s.w < 0.5 ? l : lerp(s.x, l, k);
	if (nm > 6.0) { if (n0 != n1) s.y = n0 > n1 ? 1.0 : 0.0; s.z = 1.0; } else s.z = saturate(s.z - 1.0 / 400.0);
	s.w = 1.0;
	return s;
}
// x กลางคืน 0-1 (จากสีท้องฟ้าจริง) · y โดนหน้าจอของเซิร์ฟบัง 0-1 · z เคยเห็นฟ้าแล้ว
float4 ZlNightPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 s = tex2Dlod(ZlNB, float4(0.5, 0.5, 0, 0)), t = tex2Dlod(ZlA, float4(0.5, 0.5, 0, 0));
	float ft = clamp(ZlFt, 1.0, 100.0);
	if (ZlOpt.z < 0.5) { s.y = 1.0; return s; }
	float n = 0.0, l = 0.0, all = 0.0, cover = 0.0;
	[loop] for (int y = 0; y < 14; ++y) [loop] for (int x = 0; x < 24; ++x) {
		float2 p = float2((x + 0.5) / 24.0, (y + 0.5) / 14.0);
		float d = tex2Dlod(ZlDepth, float4(p, 0, 0)).x, v = dot(tex2Dlod(ZlPre, float4(p, 0, 0)).rgb, float3(0.2126, 0.7152, 0.0722));
		if ((t.y > 0.5 ? d : 1.0 - d) <= 0.0000015) { n += 1.0; l += v; }
		all += v / 336.0;
		if (ZlDiff(p) > 0.03) cover += 1.0 / 336.0;
	}
	s.y = cover > 0.35 ? 1.0 : saturate(s.y - ft / 1500.0);
	if (t.z > 0.5 && n > 7.5) {
		float now = 1.0 - smoothstep(0.16, 0.30, l / n);
		s.x = s.z < 0.5 ? now : lerp(s.x, now, 1.0 - exp(-ft / 2500.0));
		s.z = 1.0;
	} else if (all > 0.42) s.x = lerp(s.x, 0.0, 1.0 - exp(-ft / 2500.0)); // ไม่เห็นฟ้าแต่สว่างทั้งจอ = เช้าแล้ว
	s.w = 1.0;
	return s;
}
float4 ZlNightCopyPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return tex2Dlod(ZlNA, float4(0.5, 0.5, 0, 0)); }
float4 ZlCopyPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target { return tex2Dlod(ZlA, float4(0.5, 0.5, 0, 0)); }

float3 ZlDir(float2 uv) { return ZlFwd.xyz + ZlRight.xyz * ((uv.x * 2.0 - 1.0) * ZlRight.w) + ZlUp.xyz * ((1.0 - uv.y * 2.0) * ZlUp.w); }
float ZlZ(float2 uv, float rev) { float d = tex2Dlod(ZlDepth, float4(uv, 0, 0)).x; return 1.0 / max(rev > 0.5 ? d : 1.0 - d, 0.0000001); }
float3 ZlEdge(float2 uv, float2 o, float3 p, float z, float rev)
{
	float za = ZlZ(uv + o, rev), zb = ZlZ(uv - o, rev); // ใช้ฝั่งที่ใกล้กว่า กันขอบของ
	return abs(za - z) < abs(zb - z) ? ZlDir(uv + o) * za - p : p - ZlDir(uv - o) * zb;
}
// หลังคารถ ฝากระโปรง ไหล่คน ก็หงายขึ้นเหมือนพื้น: ถ้ารอบ ๆ ในระยะ ~2 เมตรมีผิวที่ต่ำกว่าชัดเจน = เป็นของที่ตั้งอยู่บนพื้น
float ZlRaised(float3 p, float3 n, float rev)
{
	float M = ZlOpt.w > 0.0 ? ZlOpt.w : 8.3; // หน่วยต่อเมตร (จากค่ากล้องของเกม · ไม่รู้ = ราว 0.12 เมตร)
	float low = 0.0;
	[loop] for (int k = 0; k < 18; ++k) {
		float a = (k % 6) * 1.0472 + (k / 6) * 0.35, rad = (k < 6 ? 0.7 : k < 12 ? 1.3 : 2.2) * M;
		float3 q = p + float3(cos(a), sin(a), 0.0) * rad;
		float zq = dot(q, ZlFwd.xyz);
		if (zq < 1.0) continue;
		float2 v = float2(dot(q, ZlRight.xyz) / (zq * ZlRight.w), dot(q, ZlUp.xyz) / (zq * ZlUp.w)) * float2(0.5, -0.5) + 0.5;
		if (any(v < 0.0) || any(v > 1.0)) continue;
		float3 g = ZlDir(v) * ZlZ(v, rev);
		float h = dot(g - p, n) / M;
		if (h > -3.0) low += 1.0 - smoothstep(-0.32, -0.18, h); // ค่อย ๆ เปลี่ยน ไม่สลับไปมา
	}
	return saturate(low - 0.5);
}
float4 ZlLightPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float4 scene = tex2Dlod(ZlS, float4(uv, 0, 0));
	float4 s = tex2Dlod(ZlA, float4(0.5, 0.5, 0, 0));
	float4 ng = tex2Dlod(ZlNA, float4(0.5, 0.5, 0, 0));
	float amt = saturate(ZlLamp.w) * ng.z * ng.x * (1.0 - ng.y); // กลางวัน หรือหน้าจอเซิร์ฟบังอยู่ = ไม่เปลี่ยน
	if (amt <= 0.001 || s.z < 0.5 || ZlFwd.w < 0.5) return scene;
	float3 c = scene.rgb;
	float mx = max(c.r, max(c.g, c.b)), mn = min(c.r, min(c.g, c.b)), sat = (mx - mn) / max(mx, 0.001), lo = 0.22; // คงที่ ไม่ขึ้นกับว่าหันไปทางไหน
	float a = smoothstep(lo, lo + 0.45, mx) * (1.0 - smoothstep(0.45, 0.80, sat));
	if (a <= 0.004) return scene;
	float z = ZlZ(uv, s.y);
	if (z > 4000.0) return scene; // ฟ้าและของไกลเกิน ~500 เมตร
	float3 p = ZlDir(uv) * z;
	float2 px = float2(BUFFER_RCP_WIDTH, BUFFER_RCP_HEIGHT) * 2.0;
	float3 n = cross(ZlEdge(uv, float2(px.x, 0), p, z, s.y), ZlEdge(uv, float2(0, px.y), p, z, s.y));
	n /= max(length(n), 1e-20);
	if (n.z < 0.0) n = -n;
	a *= smoothstep(0.80, 0.94, n.z); // พื้นเท่านั้น ผนังไม่แตะ
	if (a <= 0.004 || p.z > -2.0) return scene; // สูงกว่ากล้อง = ไม่ใช่พื้น
	a *= 1.0 - ZlRaised(p, n, s.y);
	if (ZlOpt.z > 0.5) a *= 1.0 - smoothstep(0.012, 0.045, ZlDiff(uv)); // HUD / แชท
	float3 t = ZlLamp.rgb / max(max(ZlLamp.r, max(ZlLamp.g, ZlLamp.b)), 0.05);
	float l0 = dot(c, float3(0.2126, 0.7152, 0.0722)), l1 = dot(t, float3(0.2126, 0.7152, 0.0722));
	float3 r = lerp(c, l0.xxx, 0.5) * t * lerp(1.0, min(1.0 / max(l1, 0.25), 1.9), 0.45);
	return float4(lerp(c, saturate(r), a * amt * 0.70), scene.a);
}

technique ZanLight < ui_label = "Zan Light (Zan Booster)"; >
{
	pass { VertexShader = ZlVS; PixelShader = ZlStatePS; RenderTarget = ZlStateA; }
	pass { VertexShader = ZlVS; PixelShader = ZlCopyPS; RenderTarget = ZlStateB; }
	pass { VertexShader = ZlVS; PixelShader = ZlNightPS; RenderTarget = ZlNightA; }
	pass { VertexShader = ZlVS; PixelShader = ZlNightCopyPS; RenderTarget = ZlNightB; }
	pass { VertexShader = ZlVS; PixelShader = ZlLightPS; }
}
)FX";
}
