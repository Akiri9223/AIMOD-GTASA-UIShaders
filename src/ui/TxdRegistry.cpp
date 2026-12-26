#include "ui/TxdRegistry.h"

#include "common/Log.h"
#include "common/StringUtil.h"

#include <RenderWare.h>
#include <CTxdStore.h>
#include <TxdDef.h>
#include <safetyhook.hpp>

#include <windows.h>

#include <cstdint>
#include <cstring>

namespace uipbr {
namespace {

constexpr std::uintptr_t kAddTxdSlot = 0x731C80;
constexpr std::uintptr_t kSetCurrentTxd = 0x7319C0;
constexpr std::uintptr_t kCreateTxd = 0x731990;
constexpr std::uintptr_t kLoadTxdStream = 0x731DD0;
constexpr std::uintptr_t kLoadTxdFile = 0x7320B0;
constexpr std::uintptr_t kRemoveTxd = 0x731E90;
constexpr std::uintptr_t kRemoveTxdSlot = 0x731CD0;

safetyhook::InlineHook g_hookAddTxdSlot;
safetyhook::InlineHook g_hookSetCurrentTxd;
safetyhook::InlineHook g_hookCreateTxd;
safetyhook::InlineHook g_hookLoadTxdStream;
safetyhook::InlineHook g_hookLoadTxdFile;
safetyhook::InlineHook g_hookRemoveTxd;
safetyhook::InlineHook g_hookRemoveTxdSlot;

TxdRegistry& Registry() {
    return TxdRegistry::Instance();
}

int __cdecl HookAddTxdSlot(const char* name) {
    const int index = g_hookAddTxdSlot.ccall<int>(name);
    if (index >= 0 && name) {
        Registry().OnSlotName(index, name);
    }
    return index;
}

void __cdecl HookSetCurrentTxd(int index) {
    g_hookSetCurrentTxd.ccall<void>(index);
    Registry().OnDictionaryLoaded(index);
}

void __cdecl HookCreateTxd(int index) {
    g_hookCreateTxd.ccall<void>(index);
    Registry().OnDictionaryLoaded(index);
}

bool __cdecl HookLoadTxdStream(int index, RwStream* stream) {
    const bool result = g_hookLoadTxdStream.ccall<bool>(index, stream);
    if (result) {
        Registry().OnDictionaryLoaded(index);
    }
    return result;
}

bool __cdecl HookLoadTxdFile(int index, const char* filename) {
    const bool result = g_hookLoadTxdFile.ccall<bool>(index, filename);
    if (result) {
        Registry().OnDictionaryLoaded(index);
    }
    return result;
}

void __cdecl HookRemoveTxd(int index) {
    Registry().OnDictionaryRemoved(index);
    g_hookRemoveTxd.ccall<void>(index);
}

void __cdecl HookRemoveTxdSlot(int index) {
    Registry().OnSlotRemoved(index);
    g_hookRemoveTxdSlot.ccall<void>(index);
}

RwTexture* __cdecl TextureCallback(RwTexture* texture, void* data) {
    if (!texture || !data || !texture->raster) {
        return texture;
    }
    auto* context = static_cast<std::pair<TxdRegistry*, std::string>*>(data);
    TxdRegistry::TextureInfo info;
    info.texture = texture;
    info.dictionary = texture->dict;
    info.txdName = context->second;
    info.textureName = texture->name;
    context->first->OnTexture(info);
    return texture;
}

} // namespace

TxdRegistry& TxdRegistry::Instance() {
    static TxdRegistry instance;
    return instance;
}

bool TxdRegistry::InstallHooks() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_hooksInstalled) {
        return true;
    }

    g_hookAddTxdSlot = safetyhook::create_inline(reinterpret_cast<void*>(kAddTxdSlot),
                                                 reinterpret_cast<void*>(&HookAddTxdSlot));
    g_hookSetCurrentTxd = safetyhook::create_inline(reinterpret_cast<void*>(kSetCurrentTxd),
                                                    reinterpret_cast<void*>(&HookSetCurrentTxd));
    g_hookCreateTxd = safetyhook::create_inline(reinterpret_cast<void*>(kCreateTxd),
                                                reinterpret_cast<void*>(&HookCreateTxd));
    g_hookLoadTxdStream = safetyhook::create_inline(reinterpret_cast<void*>(kLoadTxdStream),
                                                    reinterpret_cast<void*>(&HookLoadTxdStream));
    g_hookLoadTxdFile = safetyhook::create_inline(reinterpret_cast<void*>(kLoadTxdFile),
                                                  reinterpret_cast<void*>(&HookLoadTxdFile));
    g_hookRemoveTxd = safetyhook::create_inline(reinterpret_cast<void*>(kRemoveTxd),
                                               reinterpret_cast<void*>(&HookRemoveTxd));
    g_hookRemoveTxdSlot = safetyhook::create_inline(reinterpret_cast<void*>(kRemoveTxdSlot),
                                                   reinterpret_cast<void*>(&HookRemoveTxdSlot));

    m_hooksInstalled = static_cast<bool>(g_hookAddTxdSlot) &&
                       static_cast<bool>(g_hookSetCurrentTxd) &&
                       static_cast<bool>(g_hookCreateTxd) &&
                       static_cast<bool>(g_hookLoadTxdStream) &&
                       static_cast<bool>(g_hookLoadTxdFile) &&
                       static_cast<bool>(g_hookRemoveTxd) &&
                       static_cast<bool>(g_hookRemoveTxdSlot);
    if (!m_hooksInstalled) {
        ++m_hookInstallFailures;
        // Drop any partially-created hooks so a later retry starts clean.
        g_hookAddTxdSlot.reset();
        g_hookSetCurrentTxd.reset();
        g_hookCreateTxd.reset();
        g_hookLoadTxdStream.reset();
        g_hookLoadTxdFile.reset();
        g_hookRemoveTxd.reset();
        g_hookRemoveTxdSlot.reset();
    }
    return m_hooksInstalled;
}

void TxdRegistry::UninstallHooks() {
    std::lock_guard<std::mutex> lock(m_mutex);
    g_hookAddTxdSlot.reset();
    g_hookSetCurrentTxd.reset();
    g_hookCreateTxd.reset();
    g_hookLoadTxdStream.reset();
    g_hookLoadTxdFile.reset();
    g_hookRemoveTxd.reset();
    g_hookRemoveTxdSlot.reset();
    m_hooksInstalled = false;
    m_hookInstallFailures = 0;
}

void TxdRegistry::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_slotNames.clear();
    m_dictionaryNames.clear();
    m_rasterMap.clear();
}

void TxdRegistry::RefreshLoadedDictionaries() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!CTxdStore::ms_pTxdPool) {
        return;
    }
    for (const auto& slot : m_slotNames) {
        TxdDef* definition = CTxdStore::ms_pTxdPool->GetAt(slot.first);
        if (!definition || !definition->m_pRwDictionary) {
            continue;
        }
        RwTexDictionary* dictionary = definition->m_pRwDictionary;
        m_dictionaryNames[dictionary] = slot.second;
        std::pair<TxdRegistry*, std::string> context{this, slot.second};
        RwTexDictionaryForAllTextures(dictionary, &TextureCallback, &context);
    }
}

bool TxdRegistry::LookupByRaster(RwRaster* raster, TextureInfo& out) const {
    if (!raster) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_rasterMap.find(raster);
    if (it == m_rasterMap.end()) {
        return false;
    }
    out = it->second;
    return true;
}

bool TxdRegistry::SlotName(int index, std::string& out) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_slotNames.find(index);
    if (it == m_slotNames.end()) {
        return false;
    }
    out = it->second;
    return true;
}

unsigned int TxdRegistry::TextureCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return static_cast<unsigned int>(m_rasterMap.size());
}

unsigned int TxdRegistry::DictionaryCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return static_cast<unsigned int>(m_dictionaryNames.size());
}

void TxdRegistry::OnSlotName(int index, const char* name) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_slotNames[index] = name;
}

void TxdRegistry::OnDictionaryLoaded(int index) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto slotIt = m_slotNames.find(index);
    if (slotIt == m_slotNames.end() || !CTxdStore::ms_pTxdPool) {
        return;
    }
    TxdDef* definition = CTxdStore::ms_pTxdPool->GetAt(index);
    if (!definition || !definition->m_pRwDictionary) {
        return;
    }
    m_dictionaryNames[definition->m_pRwDictionary] = slotIt->second;
    // RegisterDictionary would re-lock; inline the texture walk.
    const std::string txdName = slotIt->second;
    RwTexDictionary* dictionary = definition->m_pRwDictionary;
    std::pair<TxdRegistry*, std::string> context{this, txdName};
    RwTexDictionaryForAllTextures(dictionary, &TextureCallback, &context);
}

void TxdRegistry::OnDictionaryRemoved(int index) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!CTxdStore::ms_pTxdPool) {
        return;
    }
    TxdDef* definition = CTxdStore::ms_pTxdPool->GetAt(index);
    if (!definition || !definition->m_pRwDictionary) {
        return;
    }
    RwTexDictionary* dictionary = definition->m_pRwDictionary;
    m_dictionaryNames.erase(dictionary);
    for (auto it = m_rasterMap.begin(); it != m_rasterMap.end();) {
        if (it->second.dictionary == dictionary) {
            it = m_rasterMap.erase(it);
        } else {
            ++it;
        }
    }
}

void TxdRegistry::OnSlotRemoved(int index) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (CTxdStore::ms_pTxdPool) {
        TxdDef* definition = CTxdStore::ms_pTxdPool->GetAt(index);
        if (definition && definition->m_pRwDictionary) {
            RwTexDictionary* dictionary = definition->m_pRwDictionary;
            m_dictionaryNames.erase(dictionary);
            for (auto it = m_rasterMap.begin(); it != m_rasterMap.end();) {
                if (it->second.dictionary == dictionary) {
                    it = m_rasterMap.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
    m_slotNames.erase(index);
}

void TxdRegistry::RegisterDictionary(RwTexDictionary* dictionary, const std::string& txdName) {
    if (!dictionary) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_dictionaryNames[dictionary] = txdName;
    std::pair<TxdRegistry*, std::string> context{this, txdName};
    RwTexDictionaryForAllTextures(dictionary, &TextureCallback, &context);
}

void TxdRegistry::UnregisterDictionary(RwTexDictionary* dictionary) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_dictionaryNames.erase(dictionary);
    for (auto it = m_rasterMap.begin(); it != m_rasterMap.end();) {
        if (it->second.dictionary == dictionary) {
            it = m_rasterMap.erase(it);
        } else {
            ++it;
        }
    }
}

void TxdRegistry::OnTexture(const TextureInfo& info) {
    // Called from TextureCallback while OnDictionaryLoaded holds m_mutex.
    if (!info.texture || !info.texture->raster) {
        return;
    }
    m_rasterMap[info.texture->raster] = info;
}

} // namespace uipbr
