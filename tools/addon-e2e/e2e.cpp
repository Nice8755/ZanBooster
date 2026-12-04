// ทดสอบตัวเสริม Zan กับ ReShade ตัวจริง (บน CI Windows ไม่ต้องมีเกม)
// โปรแกรม D3D11 เล็ก ๆ โหลดรูปถนนปลอม (BC1 เทาเม็ดหิน ทึบ ปูต่อกันได้) + ใบไม้ปลอม (BC3 เขียว) แบบเดียวกับเกม (สร้างพร้อมข้อมูล)
// วาดถนนครึ่งซ้าย ใบไม้ครึ่งขวา แล้วอ่านสีบนจอเป็นระยะ → เทียบรอบที่ไม่มีตัวเสริม / มีตัวเสริม
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <random>

static uint16_t c565(float r, float g, float b) { return uint16_t((int(r * 31 + .5f) << 11) | (int(g * 63 + .5f) << 5) | int(b * 31 + .5f)); }

// รูป BC ทุกชั้น (mip) ลายเดิมทุกชั้น · bpb = 8 (BC1) หรือ 16 (BC3)
static void make_bc(UINT W, UINT levels, int bpb, uint16_t hi, uint16_t lo, uint32_t seed, std::vector<std::vector<uint8_t>> &data, std::vector<D3D11_SUBRESOURCE_DATA> &init)
{
	std::mt19937 rng(seed);
	data.resize(levels); init.resize(levels);
	for (UINT m = 0; m < levels; ++m) {
		const UINT w = W >> m ? W >> m : 1, bw = (w + 3) / 4;
		data[m].resize(size_t(bw) * bw * bpb);
		for (UINT i = 0; i < bw * bw; ++i) {
			uint8_t *b = data[m].data() + size_t(i) * bpb;
			if (bpb == 16) { b[0] = 255; b[1] = 255; for (int k = 2; k < 8; ++k) b[k] = 0; b += 8; } // อัลฟาทึบ
			b[0] = uint8_t(hi); b[1] = uint8_t(hi >> 8); b[2] = uint8_t(lo); b[3] = uint8_t(lo >> 8);
			const uint32_t idx = rng();
			memcpy(b + 4, &idx, 4);
		}
		init[m].pSysMem = data[m].data(); init[m].SysMemPitch = bw * bpb; init[m].SysMemSlicePitch = 0;
	}
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

int main(int argc, char **argv)
{
	const int frames = argc > 1 ? atoi(argv[1]) : 1500;
	const bool mrt = !(argc > 2 && strcmp(argv[2], "single") == 0); // เกมวาดพื้นลงหลายจอพร้อมกัน (G-buffer) · single = จอเดียว
	WNDCLASSW wc = {}; wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"zane2e";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowW(L"zane2e", L"Zan add-on test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 360, nullptr, nullptr, wc.hInstance, nullptr);
	DXGI_SWAP_CHAIN_DESC sd = {};
	sd.BufferCount = 1; sd.BufferDesc.Width = 512; sd.BufferDesc.Height = 256; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
	ID3D11Device *dev = nullptr; ID3D11DeviceContext *ctx = nullptr; IDXGISwapChain *sc = nullptr;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
	if (FAILED(hr)) hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
	if (FAILED(hr)) { printf("E2E device failed %08lx\n", hr); return 2; }

	// รูปแบบเกม: IMMUTABLE + ข้อมูลตอนสร้าง
	std::vector<std::vector<uint8_t>> rd, ld, gd; std::vector<D3D11_SUBRESOURCE_DATA> ri, li, gi;
	make_bc(1024, 11, 8, c565(.34f, .34f, .34f), c565(.20f, .20f, .20f), 1, rd, ri);
	// รูปความเงาของถนน: เทาเรียบ ไม่มีสี ขนาดเท่าถนน โหลดต่อจากถนน (แบบชุดรูปของเกม)
	const uint16_t gl = c565(.50f, .50f, .50f);
	make_bc(1024, 11, 8, uint16_t(gl + 1), gl, 3, gd, gi);
	make_bc(512, 10, 16, c565(.25f, .45f, .15f), c565(.18f, .35f, .10f), 2, ld, li);
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = td.Height = 1024; td.MipLevels = 11; td.ArraySize = 1; td.Format = DXGI_FORMAT_BC1_UNORM; td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture2D *road = nullptr, *leaf = nullptr, *gls = nullptr;
	if (FAILED(dev->CreateTexture2D(&td, ri.data(), &road))) { printf("E2E road tex failed\n"); return 2; }
	if (FAILED(dev->CreateTexture2D(&td, gi.data(), &gls))) { printf("E2E gloss tex failed\n"); return 2; }
	td.Width = td.Height = 512; td.MipLevels = 10; td.Format = DXGI_FORMAT_BC3_UNORM;
	if (FAILED(dev->CreateTexture2D(&td, li.data(), &leaf))) { printf("E2E leaf tex failed\n"); return 2; }
	ID3D11ShaderResourceView *srv[3] = {};
	dev->CreateShaderResourceView(road, nullptr, &srv[0]);
	dev->CreateShaderResourceView(leaf, nullptr, &srv[1]);
	dev->CreateShaderResourceView(gls, nullptr, &srv[2]);

	const char *src =
		"Texture2D t0 : register(t0); Texture2D t1 : register(t1); Texture2D t2 : register(t2); SamplerState s : register(s0);\n"
		"void vs(uint id : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD) { uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
		"struct O { float4 a : SV_Target0; float4 b : SV_Target1; };\n"
		"float4 pick(float2 uv) { float2 u = float2(frac(uv.x * 3), uv.y); return uv.x < 1.0 / 3 ? t0.Sample(s, u) : uv.x < 2.0 / 3 ? t2.Sample(s, u) : t1.Sample(s, u); }\n"
		"O ps(float4 p : SV_Position, float2 uv : TEXCOORD) { O o; o.a = pick(uv); o.b = o.a; return o; }\n";
	ID3DBlob *vb = nullptr, *pb = nullptr, *err = nullptr;
	if (FAILED(D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vb, &err)) ||
	    FAILED(D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, "ps", "ps_4_0", 0, 0, &pb, &err))) { printf("E2E shader failed %s\n", err ? (char *)err->GetBufferPointer() : ""); return 2; }
	ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr;
	dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs);
	dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps);
	D3D11_SAMPLER_DESC smp = {}; smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; smp.MaxLOD = D3D11_FLOAT32_MAX;
	ID3D11SamplerState *ss = nullptr; dev->CreateSamplerState(&smp, &ss);

	ID3D11Texture2D *bb = nullptr; sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb);
	ID3D11RenderTargetView *rtv[2] = {}; dev->CreateRenderTargetView(bb, nullptr, &rtv[0]);
	{ D3D11_TEXTURE2D_DESC gd2 = {}; gd2.Width = 512; gd2.Height = 256; gd2.MipLevels = 1; gd2.ArraySize = 1; gd2.Format = DXGI_FORMAT_R8G8B8A8_UNORM; gd2.SampleDesc.Count = 1; gd2.BindFlags = D3D11_BIND_RENDER_TARGET;
	  ID3D11Texture2D *g2 = nullptr; dev->CreateTexture2D(&gd2, nullptr, &g2); dev->CreateRenderTargetView(g2, nullptr, &rtv[1]); }
	D3D11_TEXTURE2D_DESC bd; bb->GetDesc(&bd);
	bd.Usage = D3D11_USAGE_STAGING; bd.BindFlags = 0; bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; bd.MiscFlags = 0;
	ID3D11Texture2D *st = nullptr; dev->CreateTexture2D(&bd, nullptr, &st);
	D3D11_VIEWPORT vp = { 0, 0, 512, 256, 0, 1 };

	for (int f = 0; f < frames; ++f) {
		MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
		ctx->OMSetRenderTargets(mrt ? 2 : 1, rtv, nullptr);
		ctx->RSSetViewports(1, &vp);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
		ctx->PSSetSamplers(0, 1, &ss);
		ctx->PSSetShaderResources(0, 3, srv);
		ctx->Draw(3, 0);
		if (f == 2 || f % 150 == 149) {
			ctx->CopyResource(st, bb);
			D3D11_MAPPED_SUBRESOURCE m;
			if (SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
				double a[3][3] = {}, cnt[3] = {};
				for (UINT y = 0; y < 256; ++y)
					for (UINT x = 0; x < 512; ++x) { const uint8_t *p = (const uint8_t *)m.pData + y * m.RowPitch + x * 4; const int z = x * 3 / 512; cnt[z] += 1; for (int c = 0; c < 3; ++c) a[z][c] += p[c]; }
				if (f + 1 == frames) { // ภาพสุดท้าย → shot.bmp (ให้ดูเทียบกัน)
					FILE *bf = fopen("shot.bmp", "wb");
					if (bf) {
						const uint32_t W = 512, H = 256, rs = W * 3, sz = 54 + rs * H;
						uint8_t h[54] = { 'B', 'M' };
						memcpy(h + 2, &sz, 4); h[10] = 54; h[14] = 40; memcpy(h + 18, &W, 4); memcpy(h + 22, &H, 4); h[26] = 1; h[28] = 24;
						fwrite(h, 1, 54, bf);
						std::vector<uint8_t> row(rs);
						for (int y = H - 1; y >= 0; --y) { const uint8_t *p = (const uint8_t *)m.pData + y * m.RowPitch; for (uint32_t x = 0; x < W; ++x) { row[x * 3] = p[x * 4 + 2]; row[x * 3 + 1] = p[x * 4 + 1]; row[x * 3 + 2] = p[x * 4]; } fwrite(row.data(), 1, rs, bf); }
						fclose(bf);
					}
				}
				ctx->Unmap(st, 0);
				printf("E2E frame %d road %.1f %.1f %.1f leaf %.1f %.1f %.1f gloss %.1f %.1f %.1f\n", f + 1, a[0][0] / cnt[0], a[0][1] / cnt[0], a[0][2] / cnt[0], a[2][0] / cnt[2], a[2][1] / cnt[2], a[2][2] / cnt[2], a[1][0] / cnt[1], a[1][1] / cnt[1], a[1][2] / cnt[1]);
				fflush(stdout);
			}
		}
		sc->Present(0, 0);
		Sleep(8);
	}
	printf("E2E done\n");
	return 0;
}
