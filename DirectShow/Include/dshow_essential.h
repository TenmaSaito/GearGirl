//==================================================================================
// 
// movie.hに必要なヘッダーファイル群 [dshow_essential.h]
// Author : TENMA SAITO
// Date   : 2026/5/6
// 
//==================================================================================
#ifndef _DSHOW_ESSENTIAL_H_		// インクルードガード
#define _DSHOW_ESSENTIAL_H_

//**********************************************************************************
// *** インクルードファイル ***
//**********************************************************************************
#include "d3dx9.h"							// 描画処理に必要
#include <string>							// ファイル名に必要
#include "DirectShow/Include/Streams.h"		// DirectShowのクラスを使用するのに必要

//**********************************************************************************
// *** ライブラリのリンク ***
//**********************************************************************************
#pragma comment(lib,"d3d9.lib")			// 描画処理に必要
#pragma comment(lib,"d3dx9.lib")		// d3d9.libの拡張ライブラリ
#pragma comment(lib,"dxguid.lib")		// DirectXコンポーネント(部品)使用に必要
#ifdef _DEBUG	// DEBUG用ライブラリリンク
#pragma comment(lib, "DirectShow/Lib/Debug/x86/BaseClasses.lib")		// ビデオのレンダリングに必要
#else			// RELEASE用ライブラリリンク
#pragma comment(lib, "DirectShow/Lib/Release/x86/BaseClasses.lib")		// ビデオのレンダリングに必要
#endif
#endif