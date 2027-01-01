//==================================================================================
// 
// ムービークラスのソースファイル [movie.cpp]
// Author : TENMA SAITO
// Date   : 2026/5/3
// Caution : 音声再生はXAudio2に統一する為、DirectShowでは再生しない
// 
//==================================================================================
//**********************************************************************************
// *** インクルードファイル ***
//**********************************************************************************
#include "movie.h"
#include <dshow.h>			// DirectShowを使用するのに必要
#include <algorithm>        // std::swapを使用するのに必要

//**********************************************************************************
// *** CLSIDの宣言 ***
//**********************************************************************************
struct __declspec(uuid("{C0414074-AEDE-46D3-B32A-8857E5F32436}")) CLSID_MovieConverter;

//**********************************************************************************
// *** ビデオレンダラークラス ***
//**********************************************************************************
class CMovieRenderer : public CBaseVideoRenderer
{
public:
    //******************************************************************************
    // *** ビデオの情報 ***
    //******************************************************************************
    typedef struct
    {
        LONG lWidth;		// ビデオの幅
        LONG lHeight;		// ビデオの高さ
        LONG lPitch;		// ビデオのピッチ
    } VIDEO_DESC;

    CMovieRenderer(LPUNKNOWN pUnk, ::HRESULT* pHr);
    ~CMovieRenderer();

    HRESULT CheckMediaType(const CMediaType* pmt) override;
    HRESULT SetMediaType(const CMediaType* pmt) override;
    HRESULT DoRenderSample(IMediaSample* pSample) override;
    void OnReceiveFirstSample(IMediaSample* pSample) override;

    void SetDevice(const LPDIRECT3DDEVICE9 pDevice);
    SIZE GetSize(void) const;
    LONG GetPitch(void) const;
    void GetDesc(VIDEO_DESC* pDesc) const;
    bool GetFlip(void) const;
    bool GetFinish(void) const;
    LPDIRECT3DTEXTURE9 GetTexture(void) const;
    CRITICAL_SECTION* GetLock(void);
    LPDIRECT3DTEXTURE9 SwapTexture(void);

private:
    CRITICAL_SECTION m_lock;			// クリティカルセクション
    LPDIRECT3DDEVICE9 m_pDevice;		// Direct3Dデバイス
    LPDIRECT3DTEXTURE9 m_pFrontTexture;	// 表示するテクスチャ
    LPDIRECT3DTEXTURE9 m_pBackTexture;	// 書き出すテクスチャ
    D3DFORMAT m_TextureFormat;			// テクスチャのフォーマット
    VIDEO_DESC m_desc;                  // ビデオの情報
    bool m_bUseDynamicTextures;         // ダイナミックテクスチャの使用フラグ
    bool m_bFlip;						// テクスチャ反転の有無
    bool m_bFinish;						// テクスチャの書き出しに完了したフラグ
};

//**********************************************************************************
// *** 静的メンバ変数宣言 ***
//**********************************************************************************
LPDIRECT3DDEVICE9 CMovieConverter::m_pDevice;	                // Direct3Dデバイス
CMovieConverter *CMovieConverter::m_apMovie[LABEL_MAX];		    // オブジェクトへのポインタ
CMovieConverter::INFO CMovieConverter::m_aInfo[LABEL_MAX] =     // ビデオの情報
{
    {L"data/VIDEO/sample.avi", -1},
    {L"data/VIDEO/sample2.avi", -1},
};		

//**********************************************************************************
// *** ビデオレンダラークラス ***
//**********************************************************************************

//==================================================================================
// --- コンストラクタ ---
//==================================================================================
CMovieRenderer::CMovieRenderer(LPUNKNOWN pUnk, ::HRESULT *pHr) : CBaseVideoRenderer(__uuidof(CLSID_MovieConverter), "Texture Renderer", pUnk, pHr)
{
    // 各メンバ変数のクリア
    m_pDevice = nullptr;
    m_pFrontTexture = nullptr;
    m_pBackTexture = nullptr;
    memset(&m_desc, 0, sizeof(m_desc));
    m_bUseDynamicTextures = false;
    m_bFlip = false;
    m_bFinish = false;

    // pUnkのNULLCHECK
    if (pHr == nullptr)
    { // NULLだった場合
        // 処理中断
        DebugBreak();
    }
    else
    { // NULLではなかった場合、S_OK
        *pHr = S_OK;
    }

    // クリティカルセクションを初期化
    InitializeCriticalSection(&m_lock);
}

//==================================================================================
// --- デストラクタ ---
//==================================================================================
CMovieRenderer::~CMovieRenderer()
{
    // テクスチャの解放
    if (m_pFrontTexture)
    { // テクスチャが作られていれば、Release
        m_pFrontTexture->Release();
        m_pFrontTexture = nullptr;
    }

    // テクスチャの解放
    if (m_pBackTexture)
    { // テクスチャが作られていれば、Release
        m_pBackTexture->Release();
        m_pBackTexture = nullptr;
    }

    // クリティカルセクションを破棄
    DeleteCriticalSection(&m_lock);

    // デバイスを初期化
    m_pDevice = NULL;
}

//==================================================================================
// --- デバイスの設定処理 ---
//==================================================================================
void CMovieRenderer::SetDevice(const LPDIRECT3DDEVICE9 pDevice)
{
    m_pDevice = pDevice;
}

//==================================================================================
// --- メディアタイプのチェック処理 ---
//==================================================================================
HRESULT CMovieRenderer::CheckMediaType(const CMediaType *pmt)
{
    HRESULT hr = E_FAIL;				// 正誤判定

    // ポインタのNULLCHECK
    if (pmt == nullptr)
    { // NULLだった場合
        return E_POINTER;
    }

    // メディアのフォーマットがビデオ情報のフォーマットか確認
    if (*pmt->FormatType() != FORMAT_VideoInfo)
    { // フォーマットが異なる場合、失敗
        return E_INVALIDARG;
    }

    // メディアの種類とメディアのサブタイプを確認
    if (IsEqualGUID(*pmt->Type(), MEDIATYPE_Video) &&
        IsEqualGUID(*pmt->Subtype(), MEDIASUBTYPE_RGB24))
    { // どちらもビデオと同じだった場合、成功
        hr = S_OK;
    }

    return hr;
}

//==================================================================================
// --- メディアタイプの設定処理 ---
//==================================================================================
HRESULT CMovieRenderer::SetMediaType(const CMediaType *pmt)
{
    HRESULT hr;         // 正誤判定
    UINT uWidth = 2;    // 横幅
    UINT uHeight = 2;   // 縦幅
    D3DCAPS9 caps;      // GPUのサポートタイプの確認
    VIDEOINFO *pBmp;    // ビットマップの情報が格納

    // テクスチャの確認
    if (m_pFrontTexture) 
    { // 既に存在する場合、破棄
        m_pFrontTexture->Release(); 
        m_pFrontTexture = NULL; 
    }
    
    // テクスチャの確認
    if (m_pBackTexture)
    { // 既に存在する場合、破棄
        m_pBackTexture->Release();
        m_pBackTexture = NULL;
    }

    // ビットマップ情報を取得
    pBmp = (VIDEOINFO*)pmt->Format();

    // ビットマップ情報から動画の情報を保存
    m_desc.lWidth = pBmp->bmiHeader.biWidth;           // 動画の横幅
    m_desc.lHeight = abs(pBmp->bmiHeader.biHeight);    // 動画の縦幅
    if (pBmp->bmiHeader.biSizeImage > 0) 
    { // サイズイメージがあるなら、そこからピッチ算出
        m_desc.lPitch = pBmp->bmiHeader.biSizeImage / abs(pBmp->bmiHeader.biHeight);
    }
    else 
    { // biSizeImageが0の場合は、従来の計算でピッチ算出
        m_desc.lPitch = (m_desc.lWidth * 3 + 3) & ~3;   // 24bitカラー
    }

    // テクスチャ使用時、反転が必要かを判定
    m_bFlip = (pBmp->bmiHeader.biHeight > 0) ? true : false;

    // デバイス情報を初期化
    ZeroMemory(&caps, sizeof(D3DCAPS9));

    // テクスチャがダイナミックテクスチャかチェック
    hr = m_pDevice->GetDeviceCaps(&caps);
    if (caps.Caps2 & D3DCAPS2_DYNAMICTEXTURES)
    {  // ダイナミックテクスチャの場合、フラグを立てる
        m_bUseDynamicTextures = TRUE;
    }

    // デバイスからテクスチャ作成の条件を取得
    if (caps.TextureCaps & D3DPTEXTURECAPS_POW2
        && !(caps.TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL))
    { // テクスチャが2の累乗でないと作成できない場合、各変数を累乗へ変換
        while ((LONG)uWidth < m_desc.lWidth)
        { // 横幅がビデオの横幅以上の2乗以上の値になるまで増加
            uWidth = uWidth << 1;
        }

        while ((LONG)uHeight < m_desc.lHeight)
        { // 縦幅がビデオの縦幅以上の2乗以上の値になるまで増加
            uHeight = uHeight << 1;
        }
    }
    else
    { // テクスチャが非2の累乗で作成可能なら
        // サイズをそのまま適用して、フラグをおろす
        uWidth = m_desc.lWidth;
        uHeight = m_desc.lHeight;
        m_bUseDynamicTextures = FALSE;
    }

    // デフォルトエラーを設定
    hr = E_UNEXPECTED;

    // フラグによって作成方法を変更
    if (m_bUseDynamicTextures)
    { // ダイナミックテクスチャでの作成の場合
        // 2の累乗でフロントテクスチャ作成 (D3DPOOLはDEFAULT)
        hr = m_pDevice->CreateTexture(uWidth, uHeight, 1, D3DUSAGE_DYNAMIC,
            D3DFMT_X8R8G8B8, 
            D3DPOOL_DEFAULT,
            &m_pFrontTexture,
            NULL);

        if (FAILED(hr))
        { // 作成失敗時、フラグをおろす
            m_bUseDynamicTextures = FALSE;
        }

        // 2の累乗でバックテクスチャ作成 (D3DPOOLはDEFAULT)
        hr = m_pDevice->CreateTexture(uWidth, uHeight, 1, D3DUSAGE_DYNAMIC,
            D3DFMT_X8R8G8B8,
            D3DPOOL_DEFAULT,
            &m_pBackTexture,
            NULL);

        if (FAILED(hr))
        { // 作成失敗時、フラグをおろす
            m_bUseDynamicTextures = FALSE;
        }
    }
    else
    { // ダイナミックテクスチャではない場合
        // 動画のサイズでフロントテクスチャ作成 (D3DPOOLはMANAGED)
        hr = m_pDevice->CreateTexture(uWidth, uHeight, 1, 0,
            D3DFMT_X8R8G8B8,
            D3DPOOL_MANAGED,
            &m_pFrontTexture, 
            NULL);

        // 動画のサイズでバックテクスチャ作成 (D3DPOOLはMANAGED)
        hr = m_pDevice->CreateTexture(uWidth, uHeight, 1, 0,
            D3DFMT_X8R8G8B8,
            D3DPOOL_MANAGED,
            &m_pBackTexture,
            NULL);
    }

    // テクスチャ作成に成功したか確認
    if (FAILED(hr))
    { // 失敗したなら、終了
        return hr;
    }

    D3DSURFACE_DESC d3dsd;               // テクスチャの情報

    // サーフェイスを初期化
    ZeroMemory(&d3dsd, sizeof(d3dsd));

    // 作成したテクスチャからサーフェイスを取得
    hr = m_pFrontTexture->GetLevelDesc(0, &d3dsd);
    if (FAILED(hr))
    { // 取得失敗時、終了
        return hr;
    }

    LPDIRECT3DSURFACE9 pSurf;       // テクスチャ情報へのポインタ

    // テクスチャ情報へのポインタを取得
    hr = m_pFrontTexture->GetSurfaceLevel(0, &pSurf);
    if (SUCCEEDED(hr))
    { // 取得成功時、情報を取得
        pSurf->GetDesc(&d3dsd);

        // 解放
        pSurf->Release();
    }

    // テクスチャ情報のフォーマットを保存
    m_TextureFormat = d3dsd.Format;

    // テクスチャフォーマットが利用可能か確認
    if (m_TextureFormat != D3DFMT_X8R8G8B8 &&
        m_TextureFormat != D3DFMT_A1R5G5B5)
    { // 使用不可能なタイプだった場合、失敗
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

    // 成功
    return S_OK;
}

//==================================================================================
// --- 動画のテクスチャ書き出し処理 ---
//==================================================================================
HRESULT CMovieRenderer::DoRenderSample(IMediaSample* pSample)
{
    BYTE *pBmpBuffer = nullptr;        // ビットマップへのポインタ

    // 引数のポインタのNULLCHECK
    if (pSample == nullptr)
    { // NULLだった場合、失敗
        return E_POINTER;
    }

    // メンバ変数の作成済みテクスチャのポインタのNULLCHECK
    if (m_pFrontTexture == nullptr || m_pBackTexture == nullptr)
    { // NULLだった場合、失敗
        return E_UNEXPECTED;
    }

    // 書き出したテクスチャが入れ替えられているか
    if (m_bFinish == true)
    { // まだ書き出したテクスチャが入れ替えられていなければ、処理をスキップ
        return S_FALSE;
    }

    // ビデオからビットマップを取り出す
    pSample->GetPointer(&pBmpBuffer);

    HRESULT hr;         // 各関数の正誤判定

    // テクスチャへの書き出し
    LPDIRECT3DSURFACE9 pSurf = NULL;                            // テクスチャサーフェイス
    RECT rcSrc = { 0, 0, m_desc.lWidth, m_desc.lHeight };       // 動画のサイズ

    // クリティカルセクションをロック
    EnterCriticalSection(&m_lock);

    hr = m_pBackTexture->GetSurfaceLevel(0, &pSurf);                // テクスチャからサーフェイスを取得
    if (FAILED(hr))
    { // サーフェイス取得失敗時、処理失敗
        // クリティカルセクションをアンロック
        LeaveCriticalSection(&m_lock);
        return hr;
    }

    if (pSurf)
    { // サーフェイスの取得に成功している場合
        // フォーマットによって処理変更
        if (m_TextureFormat == D3DFMT_X8R8G8B8)
        { // 32bitカラーのテクスチャの場合
            // メモリ上のRGB24データを、テクスチャのフォーマットへ変換してコピー
            hr = D3DXLoadSurfaceFromMemory(
                pSurf,            // 転送先サーフェイス
                NULL,             // NULL
                NULL,             // NULL
                pBmpBuffer,       // 転送元
                D3DFMT_R8G8B8,    // 転送元のフォーマット
                m_desc.lPitch,    // 転送元のピッチ
                NULL,             // NULL
                &rcSrc,           // 転送元領域
                D3DX_FILTER_NONE, // フィルタ
                0                 // カラーキー
            );
        }
        else if (m_TextureFormat == D3DFMT_A1R5G5B5)
        { // 16bitのテクスチャの場合
            // メモリ上のRGB24データを、テクスチャのフォーマットへ変換してコピー
            hr = D3DXLoadSurfaceFromMemory(
                pSurf,            // 転送先サーフェイス
                NULL,             // NULL
                NULL,             // NULL
                pBmpBuffer,       // 転送元
                D3DFMT_R8G8B8,    // 転送元のフォーマット
                m_desc.lPitch,    // 転送元のピッチ
                NULL,             // NULL
                &rcSrc,           // 転送元領域
                D3DX_FILTER_NONE, // フィルタ
                0                 // カラーキー
            );
        }

        // 取得したサーフェイスを解放
        pSurf->Release();
    }

    // クリティカルセクションをアンロック
    LeaveCriticalSection(&m_lock);

    // 書き出し判定
    if (FAILED(hr))
    { // 書き出し失敗時
        return hr;
    }

    // 書き出し完了フラグを立てる
    m_bFinish = true;

    // 成功
    return S_OK;
}

//==================================================================================
// --- 停止中のレンダラー呼び出し処理 ---
//==================================================================================
void CMovieRenderer::OnReceiveFirstSample(IMediaSample* pSample)
{
    // レンダラー呼び出し
    DoRenderSample(pSample);
}

//==================================================================================
// --- フロントバッファとバックバッファの入れ替え処理 ---
//==================================================================================
LPDIRECT3DTEXTURE9 CMovieRenderer::SwapTexture(void)
{
    // バッファの入れ替え
    std::swap(m_pFrontTexture, m_pBackTexture);

    // 書き出し完了フラグを下げる
    m_bFinish = false;

    // 入れ変えた後のテクスチャを返す
    return m_pFrontTexture;
}

//==================================================================================
// --- 動画のサイズ取得処理 ---
//==================================================================================
SIZE CMovieRenderer::GetSize(void) const
{
    return SIZE{ m_desc.lWidth, m_desc.lHeight };
}

//==================================================================================
// --- 動画のサイズ取得処理 ---
//==================================================================================
LONG CMovieRenderer::GetPitch(void) const
{
    return m_desc.lPitch;
}

//==================================================================================
// --- 動画の情報取得処理 ---
//==================================================================================
void CMovieRenderer::GetDesc(VIDEO_DESC *pDesc) const
{
    // 引数のNULLCHECK
    if (pDesc != NULL)
    { // NULLではない場合、書き出し
        *pDesc = m_desc;
    }
}

//==================================================================================
// --- 書き出したテクスチャの上下反転の有無の取得処理 ---
//==================================================================================
bool CMovieRenderer::GetFlip(void) const
{
    return m_bFlip;
}

//==================================================================================
// --- テクスチャ書き出しフラグの取得処理 ---
//==================================================================================
bool CMovieRenderer::GetFinish(void) const
{
    return m_bFinish;
}

//==================================================================================
// --- テクスチャの取得処理 ---
//==================================================================================
LPDIRECT3DTEXTURE9 CMovieRenderer::GetTexture(void) const
{
    return m_pFrontTexture;
}

//==================================================================================
// --- クリティカルセクションの取得処理 ---
//==================================================================================
CRITICAL_SECTION *CMovieRenderer::GetLock(void)
{
    return &m_lock;
}

//**********************************************************************************
// *** ビデオコンバータークラス ***
//**********************************************************************************

//==================================================================================
// --- コンストラクタ ---
//==================================================================================
CMovieConverter::CMovieConverter()
{
    // 各メンバ変数のクリア
    m_pTexture = nullptr;
    m_pBuilder = nullptr;
    m_pControl = nullptr;
    m_pPosition = nullptr;
    m_pEvent = nullptr;
    m_pRenderer = nullptr;
    m_pLock = nullptr;
    m_lWidth = 0;
    m_lHeight = 0;
    m_lPitch = 0;
    m_uv = D3DXVECTOR2(0, 0);
    m_bFlip = false;
    m_bSafe = false;
    m_bPlay = false;
}

//==================================================================================
// --- デストラクタ ---
//==================================================================================
CMovieConverter::~CMovieConverter()
{
}

//==================================================================================
// --- 初期化処理 ---
//==================================================================================
HRESULT CMovieConverter::Init(const LPDIRECT3DDEVICE9 pDevice, const HWND hWnd)
{
    HRESULT hr = S_OK;		// 正誤判定

    // Direct3Dデバイスの登録
    m_pDevice = pDevice;

    // [Case : 0] COMオブジェクトの初期化
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    { // COMオブジェクトの初期化に失敗した場合
        MessageBox(hWnd, "COMオブジェクトの初期化に失敗しました！", "ERROR [Case : 0]", MB_ICONERROR);
        return hr;
    }

    // 列挙型の数分レンダラークラスを作成
    for (int nCntMovie = 0; nCntMovie < LABEL_MAX; nCntMovie++)
    {
        CMovieConverter *pConverter = nullptr;      // ビデオコンバーターへのポインタ

        // [Case : 1] ビデオコンバータークラスのインスタンス生成
        pConverter = new CMovieConverter;
        if (pConverter == nullptr)
        { // コンバーターのインスタンス生成に失敗した場合
            MessageBox(hWnd, "コンバーターの生成に失敗しました！", "ERROR [Case : 1]", MB_ICONERROR);
            return S_FALSE;
        }

        // インスタンスへのポインタを保存
        m_apMovie[nCntMovie] = pConverter;

        // [Case : 2] フィルタグラフの作成
        hr = CoCreateInstance(CLSID_FilterGraph, NULL, CLSCTX_INPROC, __uuidof(IGraphBuilder), (void**)&pConverter->m_pBuilder);
        if (FAILED(hr))
        { // フィルタグラフの作成失敗時
            MessageBox(hWnd, "フィルタグラフの生成に失敗しました！", "ERROR [Case : 2]", MB_ICONERROR);
            return S_FALSE;
        }

        CMovieRenderer *pRenderer = nullptr;        // 自作レンダラーへのポインタ

        // [Case : 3] 自作レンダラーの作成
        pRenderer = new CMovieRenderer(NULL, &hr);
        if (pRenderer == NULL || FAILED(hr))
        { // レンダラーのインスタンス生成に失敗した場合
            MessageBox(hWnd, "レンダラーの生成に失敗しました！", "ERROR [Case : 3]", MB_ICONERROR);
            return S_FALSE;
        }

        // レンダラーの参照カウントを増加
        pRenderer->AddRef();

        // 生成したレンダラーの登録
        pConverter->m_pRenderer = pRenderer;

        // 生成したレンダラーのクリティカルセクションを取得
        pConverter->m_pLock = pRenderer->GetLock();

        // レンダラーにデバイスを登録
        pRenderer->SetDevice(m_pDevice);

        // [Case : 4] 登録したレンダラーのポインタをグラフに追加
        hr = pConverter->m_pBuilder->AddFilter(pConverter->m_pRenderer, L"TextureRenderer");
        if (FAILED(hr))
        { // グラフへの追加失敗時
            MessageBox(hWnd, "レンダラーフィルターの追加に失敗しました！", "ERROR [Case : 4]", MB_ICONERROR);
            return S_FALSE;
        }

        IBaseFilter *pSourceFilter = nullptr;       // ソースフィルタへのポインタ

        // [Case : 5] フィルタグラフにソースを追加
        hr = pConverter->m_pBuilder->AddSourceFilter(m_aInfo[nCntMovie].pFilename, L"SOURCE", &pSourceFilter);
        if (hr == VFW_E_NOT_FOUND)
        { // [Case : 5.1] ソースが見つからなかった場合
            std::string error;          // エラー文出力用文字列
            char aFilename[MAX_PATH];   // ファイル名変換用文字列

            // ファイル名をchar型へ変換
            wcstombs(aFilename, m_aInfo[nCntMovie].pFilename, sizeof(aFilename));

            // ファイル名を出力したエラー文作成
            error += "ソースファイルの検索に失敗しました！\n";
            error += "ソースファイルのパスを確かめてください！\n";
            error += "対象パス : ";
            error += aFilename;

            // エラー出力
            MessageBox(hWnd, error.c_str(), "ERROR [Case : 5.1]", MB_ICONERROR);
            return S_FALSE;
        }
        else if (FAILED(hr))
        { // [Case : 5.2] ソースファイルの追加に失敗した場合
            MessageBox(hWnd, "ソースファイルの追加に失敗しました！", "ERROR [Case : 5.2]", MB_ICONERROR);
            return S_FALSE;
        }

        IPin *pOutputSourceFilter = nullptr;        // 出力のソースフィルタのピンへのポインタ

        // ソースの出力ピンを取得 (取得失敗時はビデオの形式が異なるため処理変更)
        hr = pSourceFilter->FindPin(L"Output", &pOutputSourceFilter);
        if (SUCCEEDED(hr))
        { // AVI,MPEG1,VFW...の場合
            IPin *pInputTextureRenderer = nullptr;  // テクスチャレンダラーの入力ピンへのポインタ

            // [Case : 6] レンダラーの入力ピンを取得
            hr = pRenderer->FindPin(L"In", &pInputTextureRenderer);
            if (FAILED(hr))
            { // 入力ピンの取得が出来なかった場合
                MessageBox(hWnd, "入力ピンの取得に失敗しました！", "ERROR [Case : 6]", MB_ICONERROR);

                if (pOutputSourceFilter)
                { // 出力ピンが存在する場合、解放
                    pOutputSourceFilter->Release();
                    pOutputSourceFilter = nullptr;
                }

                return S_FALSE;
            }

            // [Case : 7] 2つのフィルターを接続する
            hr = pConverter->m_pBuilder->Connect(pOutputSourceFilter, pInputTextureRenderer);
            if (FAILED(hr))
            { // 接続に失敗した場合
                MessageBox(hWnd, "フィルターの接続に失敗しました！", "ERROR [Case : 7]", MB_ICONERROR);

                if (pOutputSourceFilter)
                { // 出力ピンが存在する場合、解放
                    pOutputSourceFilter->Release();
                    pOutputSourceFilter = nullptr;
                }

                if (pInputTextureRenderer)
                { // 入力ピンが存在する場合、解放
                    pInputTextureRenderer->Release();
                    pInputTextureRenderer = nullptr;
                }

                return S_FALSE;
            }

            if (pOutputSourceFilter)
            { // 出力ピンが存在する場合、解放
                pOutputSourceFilter->Release();
                pOutputSourceFilter = nullptr;
            }

            if (pInputTextureRenderer)
            { // 入力ピンが存在する場合、解放
                pInputTextureRenderer->Release();
                pInputTextureRenderer = nullptr;
            }
        }
        else
        { // WMV,MPEG2...の場合
            IBasicAudio *pAudio = nullptr;      // オーディオへのポインタ

            // [Case : 8] オーディオのインターフェースを取得
            hr = pConverter->m_pBuilder->QueryInterface(&pAudio);
            if (FAILED(hr))
            { // インターフェース取得に失敗した場合
                MessageBox(hWnd, "オーディオの取得に失敗しました！", "ERROR [Case : 8]", MB_ICONERROR);
                return S_FALSE;
            }

            // [Case : 9] レンダリングするフィルタを作成
            hr = pConverter->m_pBuilder->RenderFile(m_aInfo[nCntMovie].pFilename, NULL);
            if (FAILED(hr))
            { // フィルタ作成に失敗した場合
                MessageBox(hWnd, "レンダリングフィルターの作成に失敗しました！", "ERROR [Case : 9]", MB_ICONERROR);

                // インターフェースを解放
                if (pAudio)
                { // NULLではなかった場合
                    pAudio->Release();
                    pAudio = nullptr;
                }

                return S_FALSE;
            }

            // [Case : 10] 消音に設定
            hr = pAudio->put_Volume(-10000);
            if (FAILED(hr))
            { // 設定に失敗した場合
                MessageBox(hWnd, "音量設定に失敗しました！", "ERROR [Case : 10]", MB_ICONERROR);

                // インターフェースを解放
                if (pAudio)
                { // NULLではなかった場合
                    pAudio->Release();
                    pAudio = nullptr;
                }

                return S_FALSE;
            }

            // インターフェースを解放
            if (pAudio)
            { // NULLではなかった場合
                pAudio->Release();
                pAudio = nullptr;
            }
        }

        // [Case : 11] メディアコントロールのインターフェース取得
        hr = pConverter->m_pBuilder->QueryInterface(&pConverter->m_pControl);
        if (FAILED(hr))
        { // メディアコントロールのインターフェース取得に失敗した場合
            MessageBox(hWnd, "メディアコントロールの取得に失敗しました！", "ERROR [Case : 11]", MB_ICONERROR);
            return S_FALSE;
        }

        // [Case : 12] メディアポジションのインターフェース取得
        hr = pConverter->m_pBuilder->QueryInterface(&pConverter->m_pPosition);
        if (FAILED(hr))
        { // メディアポジションのインターフェース取得に失敗した場合
            MessageBox(hWnd, "メディアポジションの取得に失敗しました！", "ERROR [Case : 12]", MB_ICONERROR);
            return S_FALSE;
        }

        // [Case : 13] メディアイベントのインターフェース取得
        hr = pConverter->m_pBuilder->QueryInterface(&pConverter->m_pEvent);
        if (FAILED(hr))
        { // メディアイベントのインターフェース取得に失敗した場合
            MessageBox(hWnd, "メディアイベントの取得に失敗しました！", "ERROR [Case : 13]", MB_ICONERROR);
            return S_FALSE;
        }

        // [Case : 14] 動画が再生可能かをテストする
        hr = pConverter->m_pControl->Run();
        if (FAILED(hr))
        { // 再生に失敗した場合
            MessageBox(hWnd, "動画の再生に失敗しました！", "ERROR [Case : 14]", MB_ICONERROR);
            return S_FALSE;
        }

        // 動画の再生を止め、位置を初めに戻す
        pConverter->m_pControl->Pause();
        pConverter->m_pPosition->put_CurrentPosition(0);

        // テクスチャの取得
        pConverter->m_pTexture = pRenderer->GetTexture();

        D3DSURFACE_DESC textureDesc;                // テクスチャの情報
        CMovieRenderer::VIDEO_DESC desc;            // ビデオの情報

        // ビデオのサイズ取得
        pRenderer->GetDesc(&desc);

        // サイズを保存
        pConverter->m_lWidth = desc.lWidth;
        pConverter->m_lHeight = desc.lHeight;
        pConverter->m_lPitch = desc.lPitch;

        // テクスチャのサイズを取得
        pConverter->m_pTexture->GetLevelDesc(0, &textureDesc);

        // テクスチャとビデオのサイズが異なる場合に発生する余剰分を消すUV計算処理
        pConverter->m_uv.x = (FLOAT)pConverter->m_lWidth / (FLOAT)textureDesc.Width;
        pConverter->m_uv.y = (FLOAT)pConverter->m_lHeight / (FLOAT)textureDesc.Height;

        // 使用可能フラグを立てる
        pConverter->m_bSafe = true;
    }

    // 全ビデオの生成及び初期化に成功
    return S_OK;
}

//==================================================================================
// --- 終了処理 --- 
// ※ sound.cppを使用する場合、CoUninitializeのタイミングに気を付ける事！
//==================================================================================
void CMovieConverter::Uninit(void)
{
    // 列挙型の数分、終了処理
    for (int nCntMovie = 0; nCntMovie < LABEL_MAX; nCntMovie++)
    {
        CMovieConverter *&rpMovie = m_apMovie[nCntMovie];       // 解放するオブジェクトのポインタ参照

        // NULLだったらスキップ
        if (rpMovie == nullptr) continue;

        // 動画の停止
        if (rpMovie->m_pControl != nullptr)
        { // 生成されていれば、再生停止
            rpMovie->m_pControl->Stop();
        }

        // フィルターを切り離す
        if (rpMovie->m_pBuilder && rpMovie->m_pRenderer)
        { // フィルタグラフと自作レンダラーが存在するなら、切り離す
            rpMovie->m_pBuilder->RemoveFilter(rpMovie->m_pRenderer);
        }

        // メディアイベントの解放
        if (rpMovie->m_pEvent != nullptr)
        { // 生成されていれば、破棄
            rpMovie->m_pEvent->Release();
            rpMovie->m_pEvent = nullptr;
        }

        // メディアポジションの解放
        if (rpMovie->m_pPosition != nullptr)
        { // 生成されていれば、破棄
            rpMovie->m_pPosition->Release();
            rpMovie->m_pPosition = nullptr;
        }

        // メディアコントロールの解放
        if (rpMovie->m_pControl != nullptr)
        { // 生成されていれば、破棄
            rpMovie->m_pControl->Release();
            rpMovie->m_pControl = nullptr;
        }

        // フィルタグラフの解放
        if (rpMovie->m_pBuilder != nullptr)
        { // 生成されていれば、破棄
            rpMovie->m_pBuilder->Release();
            rpMovie->m_pBuilder = nullptr;
        }

        // 自作レンダラーの解放
        if (rpMovie->m_pRenderer != nullptr)
        { // 生成されていれば、破棄
            rpMovie->m_pRenderer->Release();
            rpMovie->m_pRenderer = nullptr;
        }

        // テクスチャ管理を放棄 (自作レンダラーのデストラクタで解放済み)
        rpMovie->m_pTexture = nullptr;

        // 自身を破棄
        delete rpMovie;
        rpMovie = nullptr;
    }
}

//==================================================================================
// --- 動画の再生処理 ---
//==================================================================================
void CMovieConverter::Play(const LABEL label)
{
    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、再生
        m_apMovie[label]->m_pControl->Run();
        m_apMovie[label]->m_bPlay = true;
    }
}

//==================================================================================
// --- 動画の停止処理 ---
//==================================================================================
void CMovieConverter::Stop(const LABEL label)
{
    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、停止
        m_apMovie[label]->m_pControl->Pause();
        m_apMovie[label]->m_bPlay = false;
    }
}

//==================================================================================
// --- 動画のシーク処理 ---
//==================================================================================
void CMovieConverter::SetTime(const LABEL label, const double dTime)
{
    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、シーク
        if (m_apMovie[label]->m_bPlay == false)
        {
            m_apMovie[label]->m_pControl->Run();
            m_apMovie[label]->m_pControl->Pause();
        }

        m_apMovie[label]->m_pPosition->put_CurrentPosition(dTime);
        m_apMovie[label]->m_pControl->StopWhenReady();

        if (m_apMovie[label]->m_bPlay != false)
        {
            m_apMovie[label]->m_pControl->Run();
        }
    }
}

//==================================================================================
// --- 動画の時間取得処理 ---
//==================================================================================
double CMovieConverter::GetTime(const LABEL label)
{
    double dTime = -1.0;        // 現在の時間

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、現在の時間を取得
        m_apMovie[label]->m_pPosition->get_CurrentPosition(&dTime);
    }

    // 結果を返す
    return dTime;
}

//==================================================================================
// --- 動画の再生速度設定処理 ---
//==================================================================================
void CMovieConverter::SetSpeed(const LABEL label, const double dSpeed)
{
    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、速度を設定
        m_apMovie[label]->m_pPosition->put_Rate(dSpeed);
    }
}

//==================================================================================
// --- 動画の再生速度取得処理 ---
//==================================================================================
double CMovieConverter::GetSpeed(const LABEL label)
{
    double dSpeed = -1;      // スピード

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、速度を取得
        m_apMovie[label]->m_pPosition->get_Rate(&dSpeed);
    }

    // 結果を返す
    return dSpeed;
}

//==================================================================================
// --- 動画の総再生時間取得処理 ---
//==================================================================================
double CMovieConverter::GetDuration(const LABEL label)
{
    double dDuration = -1;      // 総再生時間

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、総再生時間を取得
        m_apMovie[label]->m_pPosition->get_Duration(&dDuration);
    }

    // 結果を返す
    return dDuration;
}

//==================================================================================
// --- 動画の総再生時間取得処理 ---
//==================================================================================
D3DXVECTOR2 CMovieConverter::GetUV(const LABEL label)
{
    D3DXVECTOR2 uv = D3DXVECTOR2(0, 0);     // UV座標値

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、UV座標を取得
        uv = m_apMovie[label]->m_uv;
    }

    // 結果を返す
    return uv;
}

//==================================================================================
// --- 動画のイベント取得処理 ---
//==================================================================================
void CMovieConverter::GetEvent(const LABEL label, long *pEventCode, long *pParam1, long *pParam2, const long lTimeout)
{
    // 各変数のNULLCHECK
    if (pEventCode == nullptr || pParam1 == nullptr || pParam2 == nullptr)
    { // ポインタがどれかNULLだった場合、終了
        return;
    }

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、イベントを取得
        m_apMovie[label]->m_pEvent->GetEvent(pEventCode, pParam1, pParam2, lTimeout);
    }
}

//==================================================================================
// --- テクスチャ取得処理 ---
//==================================================================================
LPDIRECT3DTEXTURE9 CMovieConverter::GetTexture(const LABEL label)
{
    LPDIRECT3DTEXTURE9 pTexture = nullptr;      // テクスチャ

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、テクスチャを代入
        pTexture = m_apMovie[label]->m_pTexture;
    }

    // 結果を返す
    return pTexture;
}

//==================================================================================
// --- 終了時間の取得処理 ---
//==================================================================================
double CMovieConverter::GetStopTime(const LABEL label)
{
    REFTIME time = -1;       // 終了時間

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、終了時間を返す
        // 終了時間を取得
        m_apMovie[label]->m_pPosition->get_StopTime(&time);
    }

    // 使用不可能なら-1を返す
    return time;
}

//==================================================================================
// --- 反転の取得処理 ---
//==================================================================================
bool CMovieConverter::GetEnableFlip(const LABEL label)
{
    bool bFlip = false;         // 反転フラグ

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、反転フラグを代入
        bFlip = m_apMovie[label]->m_bFlip;
    }

    // 結果を返す
    return bFlip;
}

//==================================================================================
// --- 再生中フラグの取得処理 ---
//==================================================================================
bool CMovieConverter::GetPlaying(const LABEL label)
{
    bool bPlay = false;         // 反転フラグ

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、再生中フラグを代入
        bPlay = m_apMovie[label]->m_bPlay;
    }

    // 結果を返す
    return bPlay;
}

//==================================================================================
// --- 動画のサイズ取得処理 ---
//==================================================================================
SIZE CMovieConverter::GetSize(const LABEL label)
{
    SIZE size = {};             // 動画のサイズ

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合、動画のサイズを代入
        size = SIZE{ m_apMovie[label]->m_lWidth, m_apMovie[label]->m_lHeight };
    }

    // 結果を返す
    return size;
}

//==================================================================================
// --- 動画のアスペクト比取得処理 ---
//==================================================================================
SIZE CMovieConverter::GetAspectRatio(const LABEL label)
{
    SIZE aspect = {};           // 動画のアスペクト比

    if (m_apMovie[label]->m_bSafe == true)
    { // 使用可能な場合
        // 動画のサイズの最大公約数を求める
        long lRatio = GetEuclideanGcd(m_apMovie[label]->m_lWidth, m_apMovie[label]->m_lHeight);

        // 動画のアスペクト比を代入
        aspect = SIZE{ m_apMovie[label]->m_lWidth / lRatio, m_apMovie[label]->m_lHeight / lRatio };
    }

    // 結果を返す
    return aspect;
}

//==================================================================================
// --- 動画のアスペクト比を1～0に変換する処理 ---
//==================================================================================
D3DXVECTOR2 CMovieConverter::ConvertAspectRatio(const SIZE size)
{
    D3DXVECTOR2 result;         // 変換後の結果
    long lBigger = (size.cx > size.cy) ? size.cx : size.cy;     // サイズの最大値
    
    // 最大値で割って小数変換
    result.x = (float)size.cx / (float)lBigger;
    result.y = (float)size.cy / (float)lBigger;

    // 計算結果を返す
    return result;
}

//==================================================================================
// --- 2つの値の最大公約数の取得処理 ---
//==================================================================================
long CMovieConverter::GetEuclideanGcd(long a, long b)
{
    // 0を入力された場合例外
    if (a == 0 || b == 0) return -1;

    // サイズを確認して、サイズ次第で入れ替えて実行
    if (a < b) return GetEuclideanGcd(b, a);

    long lResult = a % b;       // 計算結果

    // 最大公約数が求まるまで計算
    while (lResult)
    {
        a = b;
        b = lResult;

        lResult = a % b;
    }

    // 最大公約数を返す
    return b;
}

//==================================================================================
// --- テクスチャの入れ替え処理 ---
//==================================================================================
void CMovieConverter::TrySwapTexture(const LABEL label)
{
    CMovieConverter*& rpMovie = m_apMovie[label];       // 操作するコンバーターへのポインタ参照

    // NULLだったら処理終了
    if (rpMovie == nullptr) return;

    // 一部関数を使用するためにダウンキャスト
    CMovieRenderer *pRenderer = static_cast<CMovieRenderer*>(rpMovie->m_pRenderer);     // 自作レンダラーへのポインタ

    // NULLだったら処理終了
    if (pRenderer == nullptr) return;

    if (rpMovie->m_bSafe)
    { // 使用可能なら
        // テクスチャをロックする
        if (TryEnterCriticalSection(rpMovie->m_pLock))
        { // 即時ロックに成功したなら、書き出しが完了しているか確認
            if (pRenderer->GetFinish())
            { // 書き出しが完了しているなら
                // テクスチャを入れ替えて、テクスチャを更新
                rpMovie->m_pTexture = pRenderer->SwapTexture();
            }

            // ロック解除
            LeaveCriticalSection(rpMovie->m_pLock);
        }
    }
}