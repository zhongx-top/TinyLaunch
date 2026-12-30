#pragma once
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#pragma comment(lib,"wintrust.lib")

namespace agysetup {
using std::wstring;
inline bool SignedBy(const wstring& file,const wchar_t* organization) {
    WINTRUST_FILE_INFO info{sizeof(info)};
    info.pcwszFilePath=file.c_str();
    WINTRUST_DATA trust{sizeof(trust)};
    trust.dwUIChoice=WTD_UI_NONE;
    trust.fdwRevocationChecks=WTD_REVOKE_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&info;
    trust.dwStateAction=WTD_STATEACTION_VERIFY;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    bool valid=false;
    if(WinVerifyTrust(nullptr,&action,&trust)==ERROR_SUCCESS) {
        auto provider=WTHelperProvDataFromStateData(trust.hWVTStateData);
        auto signer=provider?WTHelperGetProvSignerFromChain(provider,0,FALSE,0):nullptr;
        if(signer && signer->csCertChain && signer->pasCertChain[0].pCert) {
            wchar_t name[256]{};
            CertGetNameStringW(signer->pasCertChain[0].pCert,CERT_NAME_ATTR_TYPE,0,
                (void*)szOID_ORGANIZATION_NAME,name,256);
            valid=wcscmp(name,organization)==0;
        }
    }
    trust.dwStateAction=WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr,&action,&trust);
    return valid;
}
inline bool SignedByGoogle(const wstring& file) { return SignedBy(file,L"Google LLC"); }
}
