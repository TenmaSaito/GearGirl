//==================================================================================
// 
// ビデオのテクスチャレンダリングクラスのヘッダーファイル [movie.h]
// Author : TENMA SAITO
// Date   : 2026/5/3
// Caution : 音声再生はXAudio2に統一する為、DirectShowでは再生しない
// 
//==================================================================================
#ifndef _MOVIE_H_		// インクルードガード
#define _MOVIE_H_

//**********************************************************************************
// *** インクルードファイル ***
//**********************************************************************************
#include "DirectShow/Include/dshow_essential.h"		// DirectShow関連

//**********************************************************************************
// *** ビデオコンバータークラス ***
//**********************************************************************************
class CMovieConverter
{
public:
	//******************************************************************************
	// *** ビデオの種類 ***
	//******************************************************************************
	typedef enum
	{
		LABEL_TEST0 = 0,		// テスト用映像
		LABEL_TEST1,			// 映像2
		LABEL_MAX
	} LABEL;

	//******************************************************************************
	// *** ビデオの情報 ***
	//******************************************************************************
	typedef struct
	{
		const wchar_t *pFilename;	// ファイル名
		int nCntLoop;				// ループカウント
	} INFO;

	CMovieConverter();
	~CMovieConverter();

	static HRESULT Init(const LPDIRECT3DDEVICE9 pDevice, const HWND hWnd);
	static void Uninit(void);
	static void Play(const LABEL label);
	static void Stop(const LABEL label);
	static void SetTime(const LABEL label, const double lTime);
	static double GetTime(const LABEL label);
	static void SetSpeed(const LABEL label, const double lSpeed);
	static double GetSpeed(const LABEL label);
	static double GetDuration(const LABEL label);
	static D3DXVECTOR2 GetUV(const LABEL label);
	static void GetEvent(const LABEL label, long *pEventCode, long *pParam1, long *pParam2, const long lTimeout);
	static LPDIRECT3DTEXTURE9 GetTexture(const LABEL label);
	static double GetStopTime(const LABEL label);
	static bool GetEnableFlip(const LABEL label);
	static bool GetPlaying(const LABEL label);
	static SIZE GetSize(const LABEL label);
	static SIZE GetAspectRatio(const LABEL label);
	static D3DXVECTOR2 ConvertAspectRatio(const SIZE size);
	static void TrySwapTexture(const LABEL label);

private:
	static long GetEuclideanGcd(long a, long b);

	std::string m_filename;				// ファイル名
	LPDIRECT3DTEXTURE9 m_pTexture;		// 書き出したテクスチャ
	IGraphBuilder *m_pBuilder;			// フィルタグラフ管理
	IMediaControl *m_pControl;			// メディアの再生、停止
	IMediaPosition *m_pPosition;		// タイムラインの管理
	IMediaEvent *m_pEvent;				// イベントの通知
	IBaseFilter *m_pRenderer;			// 自作レンダー
	CRITICAL_SECTION *m_pLock;			// クリティカルセクションへのポインタ
	LONG m_lWidth;		// ビデオの幅
	LONG m_lHeight;		// ビデオの高さ
	LONG m_lPitch;		// ビデオのピッチ
	D3DXVECTOR2 m_uv;	// 余剰分を計算したUVサイズ
	bool m_bFlip;		// 反転が必要か
	bool m_bSafe;		// 使用可能か
	bool m_bPlay;		// 再生中か
	static LPDIRECT3DDEVICE9 m_pDevice;	// Direct3Dデバイス
	static INFO m_aInfo[LABEL_MAX];		// ビデオの情報
	static CMovieConverter *m_apMovie[LABEL_MAX];		// オブジェクトへのポインタ
};
#endif