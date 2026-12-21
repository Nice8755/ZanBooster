// ทดสอบตัวเสริม Zan ทุกหมวด: รูป BC1 25 รูป (ช่องละหมวด, ช่อง 0 = รูปที่ไม่ได้จด ต้องไม่เปลี่ยน)
// เขียน Zan_Tex.ini (จดรูปแต่ละรูปเป็นหมวดนั้น) ก่อนสร้างการ์ดจอ แล้ววาดเป็นตาราง 6x5 และอ่านสีเฉลี่ยของแต่ละช่อง
// ใช้: e2e_all.exe <frames> [nomark]
#define NOMINMAX
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>
#include <random>

static const char *KINDS[] = { "-", "Road", "Sidewalk", "Leaves", "Grass", "Treebark", "Wall", "Other", "Line", "Arrow", "Clouds", "Stars", "Moon", "Car", "Lightning", "Water", "Lights", "Sunflare", "Smoke", "Carlights", "Blood", "Sign", "Roadgloss", "Windows", "Pole" };
constexpr int N = 25, W = 512, LV = 10, CW = 128;

static uint16_t c565(float r, float g, float b) { auto q = [](float v, int m) { v = v < 0 ? 0 : v > 1 ? 1 : v; return int(v * m + .5f); }; return uint16_t((q(r, 31) << 11) | (q(g, 63) << 5) | q(b, 31)); }
static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; } return h; }
// เหมือน hash_level ในตัวเสริม (BC1: slice = row_pitch * แถวบล็อก)
static uint64_t hash_level(const uint8_t *p, uint32_t w, uint32_t bs = 8, DXGI_FORMAT fmt = DXGI_FORMAT_BC1_UNORM)
{
	const size_t n = size_t((w + 3) / 4 * bs) * ((w + 3) / 4);
	uint64_t h = 1469598103934665603ull;
	const uint32_t hdr[3] = { w, w, uint32_t(fmt) };
	h = fnv(h, reinterpret_cast<const uint8_t *>(hdr), sizeof(hdr));
	constexpr size_t C = 4096;
	if (n <= 3 * C) return fnv(h, p, n);
	h = fnv(h, p, C); h = fnv(h, p + n / 2 - C / 2, C); return fnv(h, p + n - C, C);
}
static void hsv(float h, float s, float v, float *o) { const float c = v * s, x = c * (1 - std::fabs(std::fmod(h * 6, 2.f) - 1)), m = v - c; float r = 0, g = 0, b = 0; int i = int(h * 6) % 6; if (i == 0) { r = c; g = x; } else if (i == 1) { r = x; g = c; } else if (i == 2) { g = c; b = x; } else if (i == 3) { g = x; b = c; } else if (i == 4) { r = x; b = c; } else { r = c; b = x; } o[0] = r + m; o[1] = g + m; o[2] = b + m; }
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

int main(int argc, char **argv)
{
	int frames = argc > 1 ? atoi(argv[1]) : 1500;
	const bool mark = !(argc > 2 && strcmp(argv[2], "nomark") == 0);
	// รูปทดสอบ: แต่ละช่องสีต่างกัน (ไม่จัด) มีเม็ดลาย ทุกชั้น mip
	std::vector<std::vector<std::vector<uint8_t>>> data(N);
	std::vector<std::vector<D3D11_SUBRESOURCE_DATA>> init(N);
	std::string ini = "[Zan textures]\n";
	for (int k = 0; k < N; ++k) {
		std::mt19937 rng(100 + k);
		float a[3], b[3];
		hsv(std::fmod(k * 0.137f, 1.f), .35f, .62f, a); hsv(std::fmod(k * 0.137f, 1.f), .40f, .40f, b);
		if (k == 0) { hsv(.80f, .70f, .70f, a); hsv(.80f, .75f, .50f, b); } // ช่องที่ไม่ได้จด: ม่วงสด ไม่เข้าหมวดไหน (ตัวเสริมไม่ควรเดาว่าเป็นอะไร)
		if (k == 0 && GetEnvironmentVariableA("ZAN_WALLDRAW", nullptr, 0) > 0) { a[0] = .74f; a[1] = .68f; a[2] = .59f; b[0] = .66f; b[1] = .60f; b[2] = .52f; } // ช่อง 0 = ผนังสีครีม
		if (k == 11) { hsv(.62f, .40f, .10f, a); hsv(.62f, .40f, .04f, b); } // ดาว: ฟ้ากลางคืนมืดแบบรูปจริง
		uint16_t hi = c565(a[0], a[1], a[2]), lo = c565(b[0], b[1], b[2]);
		if (hi <= lo) std::swap(hi, lo);
		if (hi == lo) hi = uint16_t(lo + 1);
		data[k].resize(LV); init[k].resize(LV);
		for (int m = 0; m < LV; ++m) {
			const uint32_t w = W >> m ? W >> m : 1, bw = (w + 3) / 4;
			data[k][m].resize(size_t(bw) * bw * 8);
			for (uint32_t i = 0; i < bw * bw; ++i) { uint8_t *p = data[k][m].data() + size_t(i) * 8; p[0] = uint8_t(hi); p[1] = uint8_t(hi >> 8); p[2] = uint8_t(lo); p[3] = uint8_t(lo >> 8); const uint32_t idx = rng(); memcpy(p + 4, &idx, 4); }
			init[k][m].pSysMem = data[k][m].data(); init[k][m].SysMemPitch = bw * 8;
		}
		if (k > 0 && mark) { char line[96]; snprintf(line, sizeof(line), "%016llX=%s e2e\n", (unsigned long long)(k % 2 ? hash_level(data[k][0].data(), W) : hash_level(data[k][2].data(), W >> 2) ^ 0x5A51ull), KINDS[k]); ini += line; }
	}
	if (mark) { FILE *f = fopen("Zan_Tex.ini", "wb"); if (f) { fwrite(ini.data(), 1, ini.size(), f); fclose(f); } }

	// 4.21.26 ถนนสะอาด: ช่อง 0 = แผ่นเศษขยะโปร่งใส (ต้องหายหมด) · ช่อง 7 = เส้นถนนสึก ๆ กลางช่อง (ต้องเรียบสีเดียว) · ซ้อนบนพื้นชมพู
	const bool cleanT = GetEnvironmentVariableA("ZAN_CLEANTEST", nullptr, 0) > 0;
	std::vector<std::vector<uint8_t>> cd[2];
	if (cleanT) {
		std::string add;
		for (int c = 0; c < 2; ++c) {
			std::mt19937 rng(900 + c); cd[c].resize(LV);
			for (int m = 0; m < LV; ++m) {
				const uint32_t w = W >> m ? W >> m : 1, bw = (w + 3) / 4; cd[c][m].assign(size_t(bw) * bw * 16, 0);
				for (uint32_t y = 0; y < bw; ++y) for (uint32_t x = 0; x < bw; ++x) {
					uint8_t *p = cd[c][m].data() + (size_t(y) * bw + x) * 16;
					const bool in = c == 0 ? (int(x * 2) - int(bw)) * (int(x * 2) - int(bw)) + (int(y * 2) - int(bw)) * (int(y * 2) - int(bw)) < int(bw * bw) : x >= bw / 4 && x < bw * 3 / 4;
					const uint16_t hi = in ? c565(.85f, .85f, .82f) : c565(.22f, .22f, .22f), lo = in ? c565(.5f, .5f, .46f) : c565(.18f, .18f, .18f);
					if (in) { p[0] = 235; p[1] = 130; for (int i = 2; i < 8; ++i) p[i] = uint8_t(rng()); }
					p[8] = uint8_t(hi); p[9] = uint8_t(hi >> 8); p[10] = uint8_t(lo); p[11] = uint8_t(lo >> 8); const uint32_t idx = rng(); memcpy(p + 12, &idx, 4);
				}
			}
			char b[48]; snprintf(b, sizeof(b), "%016llX=%d;", (unsigned long long)(hash_level(cd[c][2].data(), W >> 2, 16, DXGI_FORMAT_BC3_UNORM) ^ 0x5A51ull), c == 0 ? 1 : 8); add += b;
		}
		SetEnvironmentVariableA("ZAN_CLEANADD", add.c_str());
	}

	WNDCLASSW wc = {}; wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"zanall";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowW(L"zanall", L"Zan add-on all kinds", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 800, 680, nullptr, nullptr, wc.hInstance, nullptr);
	DXGI_SWAP_CHAIN_DESC sd = {};
	const bool bgra = GetEnvironmentVariableA("ZAN_BGRA", nullptr, 0) > 0; // 4.21.24 จอแบบ FiveM (B8G8R8A8)
	sd.BufferCount = 1; sd.BufferDesc.Width = CW * 6; sd.BufferDesc.Height = CW * 5; sd.BufferDesc.Format = bgra ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
	ID3D11Device *dev = nullptr; ID3D11DeviceContext *ctx = nullptr; IDXGISwapChain *sc = nullptr;
	if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx))) { printf("E2E device failed\n"); return 2; }
	ID3D11ShaderResourceView *srv[N] = {};
	for (int k = 0; k < N; ++k) {
		D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = W; td.MipLevels = LV; td.ArraySize = 1; td.Format = DXGI_FORMAT_BC1_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		ID3D11Texture2D *t = nullptr;
		if (FAILED(dev->CreateTexture2D(&td, init[k].data(), &t))) { printf("E2E tex %d failed\n", k); return 2; }
		dev->CreateShaderResourceView(t, nullptr, &srv[k]);
	}
	if (GetEnvironmentVariableA("ZAN_TWIN", nullptr, 0) > 0) { // 4.21.07 ช่อง 0 = รูปถนนเดียวกับช่อง 1 แต่ขนาดครึ่งเดียว (เกมโหลดรูปไกล/ใกล้คนละขนาด รหัสรูปเท่ากัน)
		D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = W / 2; td.MipLevels = LV - 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_BC1_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		ID3D11Texture2D *t = nullptr;
		if (FAILED(dev->CreateTexture2D(&td, init[1].data() + 1, &t))) { printf("E2E twin failed\n"); return 2; }
		dev->CreateShaderResourceView(t, nullptr, &srv[0]);
	}
	for (int c = 0; cleanT && c < 2; ++c) {
		D3D11_SUBRESOURCE_DATA in[LV] = {}; for (int m = 0; m < LV; ++m) { const uint32_t w = W >> m ? W >> m : 1; in[m].pSysMem = cd[c][m].data(); in[m].SysMemPitch = (w + 3) / 4 * 16; }
		D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = W; td.MipLevels = LV; td.ArraySize = 1; td.Format = DXGI_FORMAT_BC3_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		ID3D11Texture2D *t = nullptr;
		if (FAILED(dev->CreateTexture2D(&td, in, &t))) { printf("E2E clean failed\n"); return 2; }
		dev->CreateShaderResourceView(t, nullptr, &srv[c == 0 ? 0 : 7]);
	}
	std::string src = "SamplerState s : register(s0);\n";
	for (int k = 0; k < N; ++k) src += "Texture2D t" + std::to_string(k) + " : register(t" + std::to_string(k) + ");\n";
	src += "void vs(uint id : SV_VertexID, out float4 p : SV_Position) { float2 uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }\n";
	src += "float4 pick(float2 p) { int i = int(p.y / 128) * 6 + int(p.x / 128); float2 u = frac(p / 128);\n";
	for (int k = 0; k < N; ++k) src += "  if (i == " + std::to_string(k) + ") return t" + std::to_string(k) + ".SampleLevel(s, u, 0);\n"; // ชั้นเต็ม: mip ของรูปทดสอบเป็นจุดสุ่มแยกชั้น ไม่ใช่ย่อจริง
	src += "  return 0; }\nstruct O { float4 a : SV_Target0; float4 b : SV_Target1; };\nO ps(float4 p : SV_Position) { O o; o.a = pick(p.xy); " + std::string(cleanT ? "o.a = float4(lerp(float3(1, 0, 1), o.a.rgb, o.a.a), 1); " : "") + "o.b = o.a; return o; }\n";
	ID3DBlob *vb = nullptr, *pb = nullptr, *err = nullptr;
	if (FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vb, &err)) ||
	    FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "ps", "ps_4_0", 0, 0, &pb, &err))) { printf("E2E shader failed %s\n", err ? (char *)err->GetBufferPointer() : ""); return 2; }
	ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr;
	dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs);
	dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps);
	D3D11_SAMPLER_DESC smp = {}; smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; smp.MaxLOD = D3D11_FLOAT32_MAX;
	ID3D11SamplerState *ss = nullptr; dev->CreateSamplerState(&smp, &ss);
	ID3D11Texture2D *bb = nullptr; sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb);
	ID3D11RenderTargetView *rtv[2] = {}; dev->CreateRenderTargetView(bb, nullptr, &rtv[0]);
	D3D11_TEXTURE2D_DESC bd; bb->GetDesc(&bd);
	{ D3D11_TEXTURE2D_DESC g2 = bd; g2.BindFlags = D3D11_BIND_RENDER_TARGET; ID3D11Texture2D *t = nullptr; dev->CreateTexture2D(&g2, nullptr, &t); dev->CreateRenderTargetView(t, nullptr, &rtv[1]); }
	bd.Usage = D3D11_USAGE_STAGING; bd.BindFlags = 0; bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; bd.MiscFlags = 0;
	ID3D11Texture2D *st = nullptr; dev->CreateTexture2D(&bd, nullptr, &st);
	D3D11_VIEWPORT vp = { 0, 0, float(CW * 6), float(CW * 5), 0, 1 };
	// 4.21.20 เปลี่ยนทั้งท้องฟ้า: ฉากแบบ GTA = G-buffer 2 แผ่น + ระยะลึกกลับด้าน (ฟ้า = 0) + เมทริกซ์กล้อง 256 ไบต์ → วาดลงจอ → HUD
	char skyv[16] = {}; const bool skyT = GetEnvironmentVariableA("ZAN_SKYTEST", skyv, 16) > 0; const float yaw = float(atof(skyv)) * 3.14159265f / 180.f;
	ID3D11RenderTargetView *grt[2] = {}; ID3D11DepthStencilView *dsv = nullptr; ID3D11DepthStencilState *dss = nullptr; ID3D11Buffer *cb = nullptr;
	if (skyT) {
		D3D11_TEXTURE2D_DESC g = {}; g.Width = CW * 6; g.Height = CW * 5; g.MipLevels = g.ArraySize = 1; g.Format = DXGI_FORMAT_R8G8B8A8_UNORM; g.SampleDesc.Count = 1; g.BindFlags = D3D11_BIND_RENDER_TARGET;
		for (auto &r : grt) { ID3D11Texture2D *t = nullptr; dev->CreateTexture2D(&g, nullptr, &t); dev->CreateRenderTargetView(t, nullptr, &r); }
		g.Format = DXGI_FORMAT_D32_FLOAT; g.BindFlags = D3D11_BIND_DEPTH_STENCIL; ID3D11Texture2D *t = nullptr; dev->CreateTexture2D(&g, nullptr, &t); dev->CreateDepthStencilView(t, nullptr, &dsv);
		D3D11_DEPTH_STENCIL_DESC dd = {}; dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL; dev->CreateDepthStencilState(&dd, &dss);
		D3D11_BUFFER_DESC b = {}; b.ByteWidth = 256; b.Usage = D3D11_USAGE_DYNAMIC; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; dev->CreateBuffer(&b, nullptr, &cb);
	}
	// 4.21.30 เกมวาดหลายเธรดแบบ GTA: 16 รายการคำสั่ง ผูกรูปครั้งละ 128 ช่อง (ตัวเก่า: กรอบจดรูปไล่รายการช่องยาว ๆ ทุกครั้ง = เกมค้าง)
	const bool many = GetEnvironmentVariableA("ZAN_MANY", nullptr, 0) > 0, dragT = GetEnvironmentVariableA("ZAN_PICKOPEN", nullptr, 0) > 0;
	ID3D11DeviceContext *dc[16] = {}; std::vector<ID3D11ShaderResourceView *> wide;
	if (many) { for (auto &c : dc) if (FAILED(dev->CreateDeferredContext(0, &c))) { printf("E2E deferred failed\n"); return 2; } for (int i = 0; i < 128; ++i) wide.push_back(srv[i % N]); }
	LARGE_INTEGER qf, q0; QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0); double worst = 0, total = 0; int slow = 0;
	// 4.21.34 ZAN_ENDAT=มิลลิวินาที: ถ่ายที่เวลาเดียวกันทุกรอบ (นาฬิกาของเอฟเฟกต์เริ่มตอนสร้าง swap chain) เทียบของที่ขยับได้
	const ULONGLONG endAt = [] { char b[16] = {}; return GetEnvironmentVariableA("ZAN_ENDAT", b, 16) > 0 ? ULONGLONG(atoi(b)) : 0ull; }(), loop0 = GetTickCount64();
	if (endAt) frames = 0x7FFFFFF0;
	for (int f = 0; f < frames; ++f) {
		if (endAt && frames == 0x7FFFFFF0 && GetTickCount64() - loop0 >= endAt) { printf("E2E endat frame %d\n", f); frames = f + 1; }
		if (dragT && f == 100) { SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); SetForegroundWindow(hwnd); SetActiveWindow(hwnd); } // run_pick.py moves the mouse from outside
		{ LARGE_INTEGER q1; QueryPerformanceCounter(&q1); const double ms = (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart; q0 = q1; if (f > 300) { worst = std::max(worst, ms); total += ms; slow += ms > 200; } if (many && total > 90000) { printf("E2E STALL at frame %d\n", f); break; } }
		MSG msg;
 static int mAll = 0, mNull = 0, mMouse = 0; static POINT mPt = {}; if (dragT && f % 100 == 99) printf("E2E time messages all=%d null=%d mouse=%d last=%ld,%ld frame=%d\n", mAll, mNull, mMouse, mPt.x, mPt.y, f);
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { ++mAll; mNull += msg.message == WM_NULL; mMouse += msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST; mPt = msg.pt; TranslateMessage(&msg); DispatchMessageW(&msg); }
		ctx->OMSetRenderTargets(2, rtv, nullptr); ctx->RSSetViewports(1, &vp);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0); ctx->PSSetSamplers(0, 1, &ss);
		static const bool wallDraw = GetEnvironmentVariableA("ZAN_WALLDRAW", nullptr, 0) > 0;
		if (wallDraw) { ctx->PSSetShaderResources(0, 1, srv); ctx->Draw(3, 0); } // วาดผนังแบบเกม: ผูกรูปสีรูปเดียวแล้ววาด
		ctx->PSSetShaderResources(0, N, srv);
		if (skyT) {
			const float zero[4] = {}; ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 0.f, 0);
			ctx->OMSetDepthStencilState(dss, 0); ctx->OMSetRenderTargets(2, grt, dsv);
			static const bool nightT = GetEnvironmentVariableA("ZAN_NIGHT", nullptr, 0) > 0; const float pit = nightT ? -.2f : .35f;
			const float cp = std::cos(pit), sp = std::sin(pit), F[3] = { std::sin(yaw) * cp, std::cos(yaw) * cp, sp }, R[3] = { std::cos(yaw), -std::sin(yaw), 0 };
			const float U[3] = { R[1] * F[2] - R[2] * F[1], R[2] * F[0] - R[0] * F[2], R[0] * F[1] - R[1] * F[0] }, pos[3] = { 120.f, -340.f, 30.f };
			const float ty = .47f, tx = ty * 6.f / 5.f;
			float m[4][4][4] = {};
			for (int i = 0; i < 4; ++i) m[0][i][i] = 1.f;
			for (int i = 0; i < 3; ++i) { m[1][i][0] = R[i]; m[1][i][1] = U[i]; m[1][i][2] = -F[i]; m[3][0][i] = R[i]; m[3][1][i] = U[i]; m[3][2][i] = -F[i]; m[3][3][i] = pos[i]; m[1][3][0] -= pos[i] * R[i]; m[1][3][1] -= pos[i] * U[i]; m[1][3][2] += pos[i] * F[i]; }
			m[1][3][3] = m[3][3][3] = 1.f;
			for (int i = 0; i < 4; ++i) { m[2][i][0] = m[1][i][0] / tx; m[2][i][1] = m[1][i][1] / ty; m[2][i][3] = -m[1][i][2]; }
			m[2][3][2] = .1f;
			D3D11_MAPPED_SUBRESOURCE mp; if (SUCCEEDED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) { memcpy(mp.pData, m, 256); ctx->Unmap(cb, 0); }
			ctx->VSSetConstantBuffers(1, 1, &cb);
			const D3D11_VIEWPORT ground = { 0, float(CW * 2), float(CW * 6), float(CW * 3), .01f, .01f };
			ctx->RSSetViewports(1, &vp); { D3D11_VIEWPORT far0 = vp; far0.MaxDepth = 0; ctx->RSSetViewports(1, &far0); ctx->Draw(3, 0); }
			if (nightT) { // 4.21.30 พื้นจริง (กล้องสูง 1.6 ม.) + รถ (ฝากระโปรงสูง 1 ม.) + ผนัง: ระยะลึกเขียนจาก shader
				static ID3D11PixelShader *gps = nullptr;
				if (!gps) {
					char b[1200]; snprintf(b, sizeof(b), "float4 main(float4 p : SV_Position, out float d : SV_Depth) : SV_Target { float x = p.x / %d.0 * 2 - 1, y = 1 - p.y / %d.0 * 2; float dz = %f + y * %f * %f; float h = p.x > 260 && p.x < 420 && p.y > 470 && p.y < 560 ? 0.6 : 1.6; d = dz < 0 ? 0.1 * -dz / h : 0; if (p.x > 640 && p.x < 740 && p.y > 380 && p.y < 460) d = 0.03; return 0.2; }", CW * 6, CW * 5, sp, ty, cp);
					ID3DBlob *o = nullptr, *e = nullptr; if (FAILED(D3DCompile(b, strlen(b), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &o, &e))) { printf("E2E ground shader failed %s\n", e ? (char *)e->GetBufferPointer() : ""); return 2; }
					dev->CreatePixelShader(o->GetBufferPointer(), o->GetBufferSize(), nullptr, &gps);
				}
				ctx->RSSetViewports(1, &vp); ctx->PSSetShader(gps, nullptr, 0); for (int i = 0; i < 8; ++i) ctx->Draw(3, 0); ctx->PSSetShader(ps, nullptr, 0);
			} else { ctx->RSSetViewports(1, &ground); for (int i = 0; i < 8; ++i) ctx->Draw(3, 0); }

			ctx->OMSetRenderTargets(1, rtv, nullptr); ctx->RSSetViewports(1, &vp); ctx->Draw(3, 0);
			// 4.21.27 แสงไฟถนน: ฉากมืด (1) / กลางวัน (2) + แสงขาวบนพื้น + ของสีแดงจัด
			static const int night = [] { char b[8] = {}; GetEnvironmentVariableA("ZAN_NIGHT", b, 8); return atoi(b); }();
			if (night > 0) {
				ID3D11DeviceContext1 *c1 = nullptr; ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1);
				const float bg = night == 2 ? .60f : .05f, all[4] = { bg, bg, bg, 1 }, lit[4] = { .78f, .78f, .76f, 1 }, red[4] = { .85f, .06f, .05f, 1 };
				const D3D11_RECT r1 = { 80, 380, 280, 460 }, r2 = { 420, 380, 620, 460 }, r3 = { 260, 470, 420, 560 }, r4 = { 640, 380, 740, 460 };
				c1->ClearView(rtv[0], all, nullptr, 0); if (night == 3) { const float day[4] = { .6f, .65f, .7f, 1 }; const D3D11_RECT top = { 0, 0, CW * 6, 180 }; c1->ClearView(rtv[0], day, &top, 1); } /* กลางวัน ถนนดำ */ c1->ClearView(rtv[0], lit, &r1, 1); c1->ClearView(rtv[0], red, &r2, 1); c1->ClearView(rtv[0], lit, &r3, 1); c1->ClearView(rtv[0], lit, &r4, 1); c1->Release();
			}
			static const float skyLum = [] { char b[16] = {}; return GetEnvironmentVariableA("ZAN_SKYLUM", b, 16) > 0 ? float(atof(b)) : -1.f; }(); // 4.21.34 ฟ้าของเกมตามเวลาในเมือง
			if (skyLum >= 0) {
				ID3D11DeviceContext1 *c1 = nullptr; ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1);
				const float sc4[4] = { skyLum, skyLum, skyLum * 1.1f, 1 }; const D3D11_RECT top = { 0, 0, CW * 6, CW * 2 }; c1->ClearView(rtv[0], sc4, &top, 1); c1->Release();
			}
			const D3D11_VIEWPORT hud = { 150, 40, 60, 60, 0, 1 }; // HUD บนฟ้า (ช่อง 1 ได้สีของช่อง 5)
			ctx->PSSetShaderResources(1, 1, &srv[5]); ctx->RSSetViewports(1, &hud); ctx->Draw(3, 0);
			if (night == 4) { // 4.21.33 หน้าจอตอนตายของเซิร์ฟ: บังทั้งจอ เหลือช่องเดียวที่แสงบนพื้น
				ID3D11DeviceContext1 *c1 = nullptr; ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1);
				const float dark[4] = { .15f, .18f, .22f, 1 }; const D3D11_RECT r[4] = { { 0, 0, CW * 6, 370 }, { 0, 470, CW * 6, CW * 5 }, { 0, 370, 70, 470 }, { 290, 370, CW * 6, 470 } };
				c1->ClearView(rtv[0], dark, r, 4); c1->Release();
			}
		} else
		ctx->Draw(3, 0);
		if (many) {
			const D3D11_VIEWPORT one = { 0, 0, 1, 1, 0, 1 };
			for (auto *c : dc) {
				c->OMSetRenderTargets(2, rtv, nullptr); c->RSSetViewports(1, &one); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
				c->VSSetShader(vs, nullptr, 0); c->PSSetShader(ps, nullptr, 0); c->PSSetSamplers(0, 1, &ss);
				for (int i = 0; i < 20; ++i) { c->PSSetShaderResources(0, 128, wide.data()); c->Draw(3, 0); }
				ID3D11CommandList *cl = nullptr; c->FinishCommandList(FALSE, &cl); if (cl) { ctx->ExecuteCommandList(cl, TRUE); cl->Release(); }
			}
		}
		// 4.21.19 เกมโหลด/ทิ้งรูปตลอดเวลาแบบขับรถ: รูปถูกปล่อยทั้งที่ยังผูกอยู่และการ์ดจอยังวาดไม่เสร็จ → D3D11 ลบทีหลังในคำสั่งของตัวเสริมเอง (ตัวเก่าเกมล้ม)
		static const bool churn = GetEnvironmentVariableA("ZAN_CHURN", nullptr, 0) > 0;
		if (churn) {
			static std::vector<std::pair<ID3D11Texture2D *, ID3D11ShaderResourceView *>> ring;
			const int kinds[3] = { 1, 2, 11 };
			for (int c = 0; c < 3; ++c) {
				D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = W; td.MipLevels = LV; td.ArraySize = 1; td.Format = DXGI_FORMAT_BC1_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				ID3D11Texture2D *t = nullptr; ID3D11ShaderResourceView *v = nullptr;
				if (FAILED(dev->CreateTexture2D(&td, init[kinds[c]].data(), &t))) { printf("E2E churn create failed\n"); return 2; }
				dev->CreateShaderResourceView(t, nullptr, &v);
				ring.emplace_back(t, v);
			}
			while (ring.size() > 120) { // ตัวเก่าสุด: ผูก วาด แล้วปล่อยเลย
				auto o = ring.front(); ring.erase(ring.begin());
				ctx->PSSetShaderResources(UINT(40 + f % 8), 1, &o.second); ctx->Draw(3, 0);
				o.second->Release(); o.first->Release();
			}
		}
		static const bool moveT = GetEnvironmentVariableA("ZAN_MOVE", nullptr, 0) > 0; // 4.21.34 ถ่ายสองภาพห่างกัน 3 วินาที (shot_a.bmp แล้ว shot.bmp)
		static int mv = 0; static ULONGLONG mvAt = 0;
		if (mv == 1 && GetTickCount64() - mvAt >= 3000) { mv = 2; frames = f + 1; }
		static const bool post = GetEnvironmentVariableA("ZAN_POST", nullptr, 0) > 0; // 4.21.15 อ่านภาพหลัง ReShade วาดเอฟเฟกต์ (ของร่วงบนจอ)
		if (post && f + 1 == frames) { sc->Present(0, 0); Sleep(8); }
		static const UINT shotKey = [] { char v[16] = {}; return GetEnvironmentVariableA("ZAN_SHOTKEY", v, 16) > 0 ? UINT(atoi(v)) : 0u; }(); // 4.21.15 กดปุ่มถ่ายรูป (44 = PrintScreen ของ ReShade, อื่น = ปุ่มที่ตั้งเองในตัวเสริม)
		if (shotKey && f == frames / 3) PostMessageW(hwnd, WM_KEYDOWN, shotKey, 0x00000001);
		if (shotKey && f == frames / 3 + 6) PostMessageW(hwnd, WM_KEYUP, shotKey, 0xC0000001);
		if (f + 1 == frames) {
			ctx->CopyResource(st, bb);
			D3D11_MAPPED_SUBRESOURCE m;
			if (SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
				printf("E2E cells");
				for (int k = 0; k < N; ++k) {
					double a[3] = {}, l1 = 0, l2 = 0; const int cx = (k % 6) * CW, cy = (k / 6) * CW;
					for (int y = cy; y < cy + CW; ++y) for (int x = cx; x < cx + CW; ++x) { const uint8_t *p = (const uint8_t *)m.pData + y * m.RowPitch + x * 4; for (int c = 0; c < 3; ++c) a[c] += p[bgra ? 2 - c : c]; const double l = (p[0] + p[1] + p[2]) / 3.0; l1 += l; l2 += l * l; }
					const double n = CW * CW, sd = std::sqrt(std::max(0.0, l2 / n - (l1 / n) * (l1 / n))); // sd = ความคม/เม็ดลาย (HD ไม่เปลี่ยนสีเฉลี่ย)
					printf(" %.1f,%.1f,%.1f,%.2f", a[0] / n, a[1] / n, a[2] / n, sd);
				}
				printf("\n");
				FILE *bf = fopen("shot.bmp", "wb");
				if (bf) {
					const uint32_t BW = CW * 6, BH = CW * 5, rs = BW * 3, sz = 54 + rs * BH; uint8_t h[54] = { 'B', 'M' };
					memcpy(h + 2, &sz, 4); h[10] = 54; h[14] = 40; memcpy(h + 18, &BW, 4); memcpy(h + 22, &BH, 4); h[26] = 1; h[28] = 24; fwrite(h, 1, 54, bf);
					std::vector<uint8_t> row(rs);
					for (int y = BH - 1; y >= 0; --y) { const uint8_t *p = (const uint8_t *)m.pData + y * m.RowPitch; for (uint32_t x = 0; x < BW; ++x) { row[x * 3] = p[x * 4 + (bgra ? 0 : 2)]; row[x * 3 + 1] = p[x * 4 + 1]; row[x * 3 + 2] = p[x * 4 + (bgra ? 2 : 0)]; } fwrite(row.data(), 1, rs, bf); }
					fclose(bf);
				}
				ctx->Unmap(st, 0);
			}
			if (moveT && mv == 0) { MoveFileExA("shot.bmp", "shot_a.bmp", MOVEFILE_REPLACE_EXISTING); mvAt = GetTickCount64(); mv = 1; frames = 0x7FFFFFF0; }
		}
		sc->Present(0, 0);
		Sleep(8);
	}
	if (mark) { // 4.20.78 รูปที่จดด้วยรหัสเดิม (ชั้นเต็ม) ต้องถูกย้ายเป็นรหัสใหม่ (ชั้น 128) ใน Zan_Tex.ini
		std::string txt; FILE *f = fopen("Zan_Tex.ini", "rb");
		if (f) { char b[4096]; size_t r; while ((r = fread(b, 1, sizeof(b), f)) > 0) txt.append(b, r); fclose(f); }
		int ok = 0, old = 0;
		for (int k = 1; k < N; ++k) {
			char q[20], o[20];
			snprintf(q, sizeof(q), "%016llX", (unsigned long long)(hash_level(data[k][2].data(), W >> 2) ^ 0x5A51ull));
			snprintf(o, sizeof(o), "%016llX", (unsigned long long)hash_level(data[k][0].data(), W));
			if (txt.find(q) != std::string::npos) ++ok;
			if (txt.find(o) != std::string::npos) ++old;
		}
		printf("E2E migrate %d/%d old %d\n", ok, N - 1, old);
	}
	printf("E2E qhash"); // 4.20.89 รหัสรูปแต่ละช่อง (ทดสอบกรอบจดรูป)
	for (int k = 0; k < N; ++k) printf(" %016llX", (unsigned long long)(hash_level(data[k][2].data(), W >> 2) ^ 0x5A51ull));
	printf("\n");
	printf("E2E time worst=%.0f avg=%.1f slow=%d\n", worst, total / std::max(1, frames - 300), slow);
	printf("E2E done\n");
	return 0;
}
