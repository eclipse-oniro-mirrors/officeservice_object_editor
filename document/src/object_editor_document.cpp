/*
 * Copyright (c) Huawei Device Co., Ltd. 2026-2026. All rights reserved.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

#include "application_context.h"

#include "dirtree.h"
#include "object_editor_document.h"

namespace OHOS {
namespace ObjectEditor {
namespace {
    constexpr std::size_t MAX_DEPTH = 256;
    constexpr std::size_t MAX_VISITS = 10000;
}
// LCOV_EXCL_START
namespace fs = std::filesystem;

ObjectEditorDocument::~ObjectEditorDocument()
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "destructor oeid: %{private}s, documentId: %{private}s",
        oeid_.c_str(), documentId_.c_str());
}

ObjectEditorDocument::ObjectEditorDocument(std::unique_ptr<Storage> storage,
    std::string tmpFilePath) noexcept
    : storage_(std::move(storage)),
      tmpFileUri_(SystemUtils::GetUriFromPath(tmpFilePath))
{
    if (!storage_) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is nullptr");
        return;
    }
    DirEntry *root = storage_->GetRootEntry();
    if (root) {
        oeid_ = FormatClsidToOEid(root->Clsid());
    }
}

std::unique_ptr<ObjectEditorDocument> ObjectEditorDocument::CreateByOEid(const std::string &oeid,
    CfbVersion version)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "oeid: %{private}s", oeid.c_str());
    auto storage = std::make_unique<Storage>(oeid, version);
    if (!storage || storage->Result() != Storage::Ok) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage creation failed");
        return nullptr;
    }
    auto doc = std::make_unique<ObjectEditorDocument>(std::move(storage), std::string{});
    doc->oeid_ = oeid;
    doc->operateType_ = OperateType::CREATE_BY_OEID;
    return doc;
}

std::unique_ptr<ObjectEditorDocument> ObjectEditorDocument::CreateByFile(
    const std::string &path, [[maybe_unused]] bool isLinking)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "path: %{private}s, isLinking: %{public}d",
        path.c_str(), isLinking);
    // Auto-select the container version: payloads that cannot fit a v3
    // (512-byte sector) compound file transparently create a v4 (4096-byte
    // sector) document instead of failing, with no external API change.
    const CfbVersion version = IsSourceFileOverV3Limit(path) ? CfbVersion::V4 : CfbVersion::V3;
    static constexpr char kDefaultOEid[] = "00000000000000000000000000000000";
    auto documentPtr = CreateByOEid(kDefaultOEid, version);
    if (!documentPtr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "CreateByOEid failed");
        return nullptr;
    }
    documentPtr->oriFileUri_ = SystemUtils::GetUriFromPath(path);
    documentPtr->operateType_ = OperateType::CREATE_BY_FILE;
    documentPtr->SetLinking(isLinking);
    return documentPtr;
}

std::unique_ptr<ObjectEditorDocument> ObjectEditorDocument::LoadFromFile(const std::string &path)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "path: %{private}s", path.c_str());
    auto storage = std::make_unique<Storage>(path.c_str());
    if (!storage || storage->Result() != Storage::Ok) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage creation failed");
        return nullptr;
    }

    auto doc = std::make_unique<ObjectEditorDocument>(std::move(storage), std::string{});
    doc->operateType_ = OperateType::EDIT;
    doc->userTmpFilePath_ = path;
    return doc;
}

std::string ObjectEditorDocument::GetOEid() const
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    return oeid_;
}

void ObjectEditorDocument::SetOEid(const std::string &oeid)
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    oeid_ = oeid;
}

bool ObjectEditorDocument::FlushOEid()
{
    // Copy shared_ptr under docMutex_ to keep Storage alive after lock release.
    // Using a raw pointer (storage_.get()) would risk use-after-free if another
    // thread replaces storage_ via RestoreStorage() or RebuildAndFlush().
    std::shared_ptr<Storage> storagePtr;
    std::string oeid;
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        if (!storage_) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is null");
            return false;
        }
        storagePtr = storage_;
        oeid = oeid_;
    }
    DirEntry *root = storagePtr->GetRootEntry();
    if (!root) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "root entry is null");
        return false;
    }

    const auto clsidOpt = ParseOEidToClsid(oeid);
    if (!clsidOpt) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "parse oeid failed");
        return false;
    }

    root->SetClsid(*clsidOpt, std::size(*clsidOpt));
    return storagePtr->Flush();
}

std::string ObjectEditorDocument::GetOEidInternal() const
{
    std::shared_ptr<Storage> storagePtr;
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        if (!storage_) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is null");
            return std::string{};
        }
        storagePtr = storage_;
    }
    DirEntry *root = storagePtr->GetRootEntry();
    if (!root) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "root entry is null");
        return std::string{};
    }
    return std::string(reinterpret_cast<const char*>(root->Clsid().data()), root->Clsid().size());
}

std::shared_ptr<Storage> ObjectEditorDocument::GetRootStorage() noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    return storage_;
}

std::shared_ptr<const Storage> ObjectEditorDocument::GetRootStorage() const noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    return storage_;
}

std::optional<std::string> ObjectEditorDocument::GetOriFileUri() const noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    if (oriFileUri_.empty()) {
        return std::nullopt;
    }
    return oriFileUri_;
}

void ObjectEditorDocument::SetOriFileUri(const std::string &oriFileUri) noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    oriFileUri_ = oriFileUri;
}

std::optional<std::string> ObjectEditorDocument::GetTmpFileUri() const noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    if (tmpFileUri_.empty()) {
        return std::nullopt;
    }
    return tmpFileUri_;
}

void ObjectEditorDocument::SetTmpFileUri(const std::string &tmpFileUri) noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    tmpFileUri_ = tmpFileUri;
}

std::optional<std::string> ObjectEditorDocument::GetNativeFileUri() const noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    if (nativeFileUri_.empty()) {
        return std::nullopt;
    }
    return nativeFileUri_;
}

void ObjectEditorDocument::SetNativeFileUri(const std::string &nativeFileUri) noexcept
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    nativeFileUri_ = nativeFileUri;
}

void ObjectEditorDocument::RestoreStorage()
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    storage_ = std::make_shared<Storage>(GetTmpFilePath().c_str());
}

bool ObjectEditorDocument::FlushCopyUserTmp(const std::shared_ptr<Storage> &storage,
    const std::string &userTmpPath,
    const std::string &tmpFilePath)
{
    if (!storage || storage->IsDirty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is dirty or null");
        return false;
    }
    std::filesystem::path sourcePath(userTmpPath);
    std::filesystem::path targetPath(tmpFilePath);
    std::error_code copyEc;
    std::filesystem::copy_file(sourcePath, targetPath,
        std::filesystem::copy_options::overwrite_existing, copyEc);
    if (copyEc) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "copy file failed, error: %{public}s",
            copyEc.message().c_str());
        return false;
    }
    return true;
}

bool ObjectEditorDocument::GenerateAndSaveTempFile(const std::shared_ptr<Storage> &storage,
    std::string &outTmpFileUri)
{
    const auto base = std::filesystem::current_path();
    std::random_device rd;
    std::mt19937_64 generator(rd());
    std::uniform_int_distribution<uint64_t> distribution;

    static constexpr char kHexAlphabet[] = "0123456789abcdef";
    constexpr uint32_t ATTEMPT_TIMES = 64;
    constexpr uint32_t FILENAME_SUFFIX_SIZE = 16;
    for (uint32_t attempt = 0; attempt < ATTEMPT_TIMES; ++attempt) {
        auto value = distribution(generator);
        std::array<char, FILENAME_SUFFIX_SIZE + 1> suffix{};
        for (uint32_t index = 0; index < FILENAME_SUFFIX_SIZE; ++index) {
            suffix[FILENAME_SUFFIX_SIZE - 1 - index] = kHexAlphabet[value & 0x0Fu];
            value >>= 4U;
        }

        std::string filename = "oe-storage-";
        filename.append(suffix.data(), FILENAME_SUFFIX_SIZE);
        filename.append(".bin");
        std::filesystem::path candidate = base / filename;
        if (std::filesystem::exists(candidate)) {
            OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "candidate exists, try next");
            continue;
        }

        if (!storage->SaveToFile(candidate.string().c_str())) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
                "save to file failed, candidate: %{private}s", candidate.string().c_str());
            return false;
        }
        outTmpFileUri = SystemUtils::GetUriFromPath(candidate.string());
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT,
            "Generate and save temp file success, path: %{private}s", candidate.string().c_str());
        return true;
    }
    OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Failed to generate unique temp file name");
    return false;
}

bool ObjectEditorDocument::FlushDispatch(const std::shared_ptr<Storage> &storage, bool hasUserTmp,
    bool hasTmpFilePath,
    const std::string &userTmpPath, const std::string &tmpFilePath,
    bool &doRestore, bool &clearUserTmp, std::string &newTmpFileUri)
{
    if (hasUserTmp && !hasTmpFilePath) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "Direct flush without temp file");
        return storage->Flush();
    }
    if (hasUserTmp && hasTmpFilePath) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "Copy user temp file to temp file");
        if (!FlushCopyUserTmp(storage, userTmpPath, tmpFilePath)) {
            return false;
        }
        doRestore = true;
        clearUserTmp = true;
        return true;
    }
    if (hasTmpFilePath) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "Temp file path exists");
        if (std::filesystem::exists(std::filesystem::path(tmpFilePath))) {
            OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "Direct flush to existing file");
            return storage->Flush();
        }
        return storage->SaveToFile(tmpFilePath.c_str());
    }
    return GenerateAndSaveTempFile(storage, newTmpFileUri);
}

bool ObjectEditorDocument::Flush()
{
    // Phase 1: Snapshot state and copy shared_ptr under docMutex_, then release
    // before calling Storage methods. The shared_ptr keeps Storage alive even if
    // another thread replaces storage_ via RestoreStorage() or RebuildAndFlush().
    bool hasUserTmp = false;
    std::string userTmpPath;
    std::string tmpFilePath;
    std::shared_ptr<Storage> storagePtr;
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "oeid: %{private}s, operateType: %{public}d",
            oeid_.c_str(), static_cast<int32_t>(operateType_));
        if (!storage_) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is null");
            return false;
        }
        hasUserTmp = !userTmpFilePath_.empty();
        userTmpPath = userTmpFilePath_;
        tmpFilePath = SystemUtils::GetPathFromUri(tmpFileUri_);
        storagePtr = storage_;
    }

    // Phase 2: Check rebuild (ShouldRebuild manages its own locking)
    if (ShouldRebuild()) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "Need rebuild before flush");
        return RebuildAndFlush();
    }

    // Phase 3: I/O operations without docMutex_ held; storagePtr keeps Storage alive
    const bool hasTmpFilePath = !tmpFilePath.empty();
    bool doRestore = false;
    bool clearUserTmp = false;
    std::string newTmpFileUri;

    bool result = FlushDispatch(storagePtr, hasUserTmp, hasTmpFilePath, userTmpPath, tmpFilePath,
        doRestore, clearUserTmp, newTmpFileUri);

    // Phase 4: Update state under docMutex_
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        if (doRestore) {
            RestoreStorage();
        }
        if (clearUserTmp) {
            userTmpFilePath_.clear();
        }
        if (!newTmpFileUri.empty()) {
            tmpFileUri_ = newTmpFileUri;
        }
    }
    return result;
}

namespace {
bool AtomicReplaceFile(const std::string &tempPath, const std::string &targetPath)
{
    std::error_code ec;
    return fs::copy_file(tempPath, targetPath, fs::copy_options::overwrite_existing, ec);
}
} // namespace

std::string GenerateTempPath(const std::string &targetPath, const std::string documentId)
{
    std::string sandboxPath = "";
    std::shared_ptr<OHOS::AbilityRuntime::ApplicationContext> context =
        AbilityRuntime::Context::GetApplicationContext();
    if (context == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "get context failed");
        return sandboxPath;
    }
    std::string fileDirPath = context->GetTempDir();
    if (fileDirPath.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "get sandboxPath failed");
        return sandboxPath;
    }
    sandboxPath = fileDirPath + '/' + documentId;
    // documentId arrives via IPC (Unmarshalling) and becomes a sandbox subdirectory
    // name; validate the assembled path before any filesystem use to block traversal.
    // Empty is rejected explicitly: ValidateAndNormalizePath tolerates a bare dir path.
    std::string canonicalSandboxPath;
    if (documentId.empty() ||
        !SystemUtils::ValidateAndNormalizePath(sandboxPath, canonicalSandboxPath)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "sandboxPath is invalid");
        return "";
    }
    sandboxPath = canonicalSandboxPath;
    fs::path targetDirPath(sandboxPath);
    std::error_code ec;
    fs::create_directories(targetDirPath, ec);
    if (ec) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::CLIENT, "create directories failed, ec: %{public}d", ec.value());
        return "";
    }
    thread_local std::random_device rd;
    thread_local std::mt19937 gen(rd());
    constexpr uint32_t PATH_LEN = 16;
    thread_local std::uniform_int_distribution<> dis(0, PATH_LEN - 1);
    static constexpr char kHex[] = "0123456789abcdef";

    std::ostringstream ss;
    ss << sandboxPath << "/ole.bin.rebuilding.";
    for (uint32_t i = 0; i < PATH_LEN; ++i) {
        ss << kHex[dis(gen)];
    }
    return ss.str();
}

void ObjectEditorDocument::TraverseDirectory(const std::shared_ptr<Storage> &storage,
    const std::string &path, std::size_t depth,
    uint64_t &total, std::size_t &visitCount) const
{
    if (!storage) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is null");
        return;
    }
    if (total == std::numeric_limits<uint64_t>::max()) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "total is max, stop traverse");
        return;
    }
    if (depth > MAX_DEPTH) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "depth is max, stop traverse");
        total = std::numeric_limits<uint64_t>::max();
        return;
    }
    if (visitCount++ >= MAX_VISITS) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "visit count is max, stop traverse");
        total = std::numeric_limits<uint64_t>::max();
        return;
    }

    std::vector<const DirEntry *> entries;
    if (!storage->ListEntriesAt(path, entries)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "list entries failed, path: %{private}s", path.c_str());
        return;
    }

    for (const DirEntry *e : entries) {
        if (e == nullptr) {
            continue;
        }

        std::string fullPath = (path == "/") ? ("/" + e->Name()) : (path + "/" + e->Name());
        if (e->IsFile()) {
            const uint64_t size = e->Size();
            if (total > std::numeric_limits<uint64_t>::max() - size) {
                total = std::numeric_limits<uint64_t>::max();
                return;
            }
            total += size;
        } else if (e->IsDir()) {
            TraverseDirectory(storage, fullPath, depth + 1, total, visitCount);
        }
    }
}

uint64_t ObjectEditorDocument::ComputeLiveDataSize(const std::shared_ptr<Storage> &storage) const
{
    uint64_t total = 0;
    std::size_t visitCount = 0;
    TraverseDirectory(storage, "/", 0, total, visitCount);
    return total;
}

bool ObjectEditorDocument::ShouldRebuild() const
{
    // Snapshot state and copy shared_ptr under docMutex_, then release before
    // calling Storage methods. The shared_ptr keeps Storage alive even if another
    // thread replaces storage_ concurrently.
    std::string targetPath;
    std::shared_ptr<Storage> storagePtr;
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        if (!storage_) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "storage is null");
            return false;
        }
        targetPath = SystemUtils::GetPathFromUri(tmpFileUri_);
        storagePtr = storage_;
    }

    if (targetPath.empty()) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "tmp file path is empty, no rebuild");
        return false;
    }

    std::error_code ec;
    const auto fileSizeRaw = std::filesystem::file_size(targetPath, ec);
    if (ec || fileSizeRaw == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "get file size failed, error: %{public}s",
            ec.message().c_str());
        return false;
    }
    if (fileSizeRaw > std::numeric_limits<uint64_t>::max()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "file size is max, stop traverse");
        return false;
    }

    const uint64_t fileSize = static_cast<uint64_t>(fileSizeRaw);
    // ComputeLiveDataSize calls Storage methods - docMutex_ must not be held here.
    // storagePtr keeps Storage alive during the traversal.
    const uint64_t liveDataSize = ComputeLiveDataSize(storagePtr);
    if (liveDataSize >= fileSize) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "live data size is greater than file size, no rebuild");
        return false;
    }

    const uint64_t wasteBytes = fileSize - liveDataSize;
    constexpr uint64_t MIN_WASTE_BYTES = 8ULL * 1024 * 1024;
    constexpr uint64_t MIN_FILE_SIZE = 64ULL * 1024;
    constexpr uint32_t NUM_BASE = 10;
    constexpr uint32_t WASTE_RATIO = 3;
    constexpr uint64_t kMaxSafeFileSize = std::numeric_limits<uint64_t>::max() / NUM_BASE;

    bool ratioCheck = false;
    if (fileSize > kMaxSafeFileSize) {
        ratioCheck = wasteBytes >= (fileSize / NUM_BASE) * WASTE_RATIO;
    } else {
        ratioCheck = wasteBytes * NUM_BASE >= fileSize * WASTE_RATIO;
    }

    return fileSize > MIN_FILE_SIZE && wasteBytes >= MIN_WASTE_BYTES && ratioCheck;
}

bool ObjectEditorDocument::CopyStreamData(Storage *src, Storage *dst, const std::string &path, uint64_t size)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "path: %{private}s, size: %{public}" PRIu64,
        path.c_str(), size);
    if (!src || !dst) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "src is null or dst is null");
        return false;
    }
    std::shared_ptr<Stream> dstStream = dst->GetStream(path, true);
    if (!dstStream) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "dst stream is null, path: %{private}s", path.c_str());
        return false;
    }
    if (size == 0) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "size is 0, skip copy");
        return true;
    }
    std::shared_ptr<Stream> srcStream = src->GetStream(path, false);
    if (!srcStream) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "src stream is null, path: %{private}s", path.c_str());
        return false;
    }
    if (size > std::numeric_limits<size_t>::max()) {
        return false;
    }
    constexpr uint64_t kChunkSize = 1ULL * 1024 * 1024;
    const std::size_t bufferSize = static_cast<std::size_t>(std::min<uint64_t>(kChunkSize, size));
    std::vector<std::uint8_t> buffer(bufferSize);
    srcStream->Seek(0);
    dstStream->Seek(0);
    uint64_t remaining = size;
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "Copy loop start, bufferSize: %{public}zu", bufferSize);
    while (remaining > 0) {
        const std::size_t toRead = static_cast<std::size_t>(
            std::min<uint64_t>(remaining, static_cast<uint64_t>(buffer.size())));

        auto bytesRead = srcStream->Read(buffer.data(), static_cast<std::streamsize>(toRead));
        if (bytesRead <= 0 || bytesRead > static_cast<std::streamsize>(toRead)) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
                "Read out of range, expected: %{public}u, actual: %{public}" PRIu64 ", path: %{private}s",
                static_cast<uint32_t>(toRead), static_cast<uint64_t>(bytesRead), path.c_str());
            return false;
        }
        dstStream->Write(buffer.data(), static_cast<std::uint32_t>(bytesRead));
        if (dstStream->Fail()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "dst stream fail, path: %{private}s", path.c_str());
            return false;
        }

        remaining -= static_cast<uint64_t>(bytesRead);
    }
    return true;
}

bool ObjectEditorDocument::CopyAllStreamRecursivelyImpl(Storage *src, Storage *dst,
    const std::string& path, std::size_t depth, std::size_t &visitCount)
{
    if (!src || !dst) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "src is null or dst is null");
        return false;
    }
    if (depth > MAX_DEPTH) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "depth is max, stop copy");
        return false;
    }
    if (visitCount++ >= MAX_VISITS) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "visit count is max, stop copy");
        return false;
    }
    std::vector<const DirEntry *> entries;
    if (!src->ListEntriesAt(path, entries)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "list entries failed, path: %{private}s", path.c_str());
        return false;
    }
    for (const DirEntry *entry : entries) {
        if (!entry) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "entry is null");
            return false;
        }
        if (!entry->IsFile() && !entry->IsDir()) {
            OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "entry is not file or dir, skip");
            return false;
        }
        std::string fullPath = path;
        if (path != "/") {
            fullPath += "/";
        }
        fullPath += entry->Name();

        if (entry->IsDir()) {
            DirEntry *newDir = dst->GetStorage(fullPath, true);
            if (!newDir) {
                return false;
            }
            newDir->SetClsid(entry->Clsid(), std::size(entry->Clsid()));
            if (!CopyAllStreamRecursivelyImpl(src, dst, fullPath, depth + 1, visitCount))
                return false;
            continue;
        }

        if (!CopyStreamData(src, dst, fullPath, entry->Size()))
            return false;
    }
    return true;
}

bool ObjectEditorDocument::CopyAllStreamsRecursively(Storage *src, Storage *dst, const std::string &basePath)
{
    if (!src || !dst) {
        return false;
    }
    std::size_t visitCount = 0;
    return CopyAllStreamRecursivelyImpl(src, dst, basePath, 0, visitCount);
}

std::string GenerateSafeTempPath(const std::string &targetPath, const std::string &documentId)
{
    constexpr uint32_t ATTEMPT_COUNT = 64;
    std::string tempPath;
    for (uint32_t attempt = 0; attempt < ATTEMPT_COUNT; ++attempt) {
        tempPath = GenerateTempPath(targetPath, documentId);
        std::error_code existsEc;
        if (!std::filesystem::exists(tempPath, existsEc) && !existsEc) {
            return tempPath;
        }
        if (existsEc || attempt == ATTEMPT_COUNT - 1) {
            return "";
        }
    }
    return "";
}

struct TempGuard {
    std::string path;
    bool shouldClean = true;
    ~TempGuard()
    {
        if (shouldClean && !path.empty()) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
};

bool ObjectEditorDocument::RebuildAndFlush()
{
    // Phase 1: Snapshot state and copy shared_ptr under docMutex_, then release
    // for I/O operations. The shared_ptr keeps old Storage alive even if another
    // thread replaces storage_ concurrently.
    std::string targetPath;
    std::string oeid;
    std::string documentId;
    std::shared_ptr<Storage> oldStorage;
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        targetPath = SystemUtils::GetPathFromUri(tmpFileUri_);
        oeid = oeid_;
        documentId = documentId_;
        oldStorage = storage_;
    }

    if (targetPath.empty()) {
        OBJECT_EDITOR_LOGD(ObjectEditorDomain::DOCUMENT, "No target path, direct flush");
        return oldStorage && oldStorage->Flush();
    }

    // Phase 2: Rebuild without docMutex_ (I/O intensive operations)
    std::string tempPath = GenerateSafeTempPath(targetPath, documentId);
    if (tempPath.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "GenerateSafeTempPath failed");
        return false;
    }
    TempGuard guard{tempPath, true};
    // Preserve the container version across rebuilds so a v4 document is not
    // silently downgraded to v3 (which would re-introduce the 2GB cap).
    const CfbVersion rebuildVersion = (oldStorage && oldStorage->MajorVersion() == MAJOR_VERSION_V4) ?
        CfbVersion::V4 : CfbVersion::V3;
    auto newDoc = ObjectEditorDocument::CreateByOEid(oeid, rebuildVersion);
    if (!newDoc) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "CreateByOEid failed, oeid: %{private}s", oeid.c_str());
        return false;
    }
    auto newStorage = newDoc->GetRootStorage();
    if (!newStorage) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "GetRootStorage failed");
        return false;
    }
    if (!newStorage->SaveToFile(tempPath.c_str())) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
            "SaveToFile failed, tempPath: %{private}s", tempPath.c_str());
        return false;
    }
    // oldStorage keeps the old Storage alive during the copy even if another
    // thread replaces storage_ concurrently.
    if (!CopyAllStreamsRecursively(oldStorage.get(), newStorage.get(), "/")) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "CopyAllStreamsRecursively failed");
        return false;
    }
    if (!newStorage->Flush()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "New storage flush failed");
        return false;
    }

    {
        auto verify = std::make_unique<ObjectEditor::Storage>(tempPath.c_str());
        if (!verify || verify->Result() != ObjectEditor::Storage::Ok) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
                "Verify failed, tempPath: %{private}s", tempPath.c_str());
            return false;
        }
    }

    newDoc.reset();

    // Phase 3: Replace file and update storage_ under docMutex_ to prevent
    // concurrent access to storage_ during file replacement.
    {
        std::lock_guard<std::recursive_mutex> lock(docMutex_);
        if (!AtomicReplaceFile(tempPath, targetPath)) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
                "AtomicReplaceFile failed, tempPath: %{private}s, targetPath: %{private}s",
                tempPath.c_str(), targetPath.c_str());
            return false;
        }
        guard.shouldClean = false;
        auto reloaded = std::make_shared<ObjectEditor::Storage>(targetPath.c_str());
        if (!reloaded || reloaded->Result() != ObjectEditor::Storage::Ok) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT,
                "Reload failed, targetPath:%{private}s", targetPath.c_str());
            storage_.reset();
            return false;
        }
        storage_ = reloaded;
    }
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::DOCUMENT, "success, targetPath: %{private}s", targetPath.c_str());
    return true;
}

bool ObjectEditorDocument::Marshalling(Parcel &parcel) const
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    if (!parcel.WriteString(oeid_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write oeid failed");
        return false;
    }
    if (!parcel.WriteBool(isLinking_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write isLinking failed");
        return false;
    }
    if (!parcel.WriteString(tmpFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write tmpFileUri failed");
        return false;
    }
    if (!parcel.WriteString(oriFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write oriFileUri failed");
        return false;
    }
    if (!parcel.WriteString(snapshotUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write snapshotUri failed");
        return false;
    }
    if (!parcel.WriteString(nativeFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write nativeFileUri failed");
        return false;
    }
    if (!parcel.WriteInt32(static_cast<int32_t>(operateType_))) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write operateType failed");
        return false;
    }
    if (!parcel.WriteString(documentId_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Write documentId failed");
        return false;
    }
    return true;
}

ObjectEditorDocument *ObjectEditorDocument::Unmarshalling(Parcel &parcel)
{
    ObjectEditorDocument *doc = new (std::nothrow) ObjectEditorDocument();
    if (doc == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "Create ObjectEditorDocument failed");
        return nullptr;
    }
    if (!parcel.ReadString(doc->oeid_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read oeid failed");
        delete doc;
        return nullptr;
    }
    doc->isLinking_ = false;
    if (!parcel.ReadBool(doc->isLinking_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read isLinking_ failed");
        delete doc;
        return nullptr;
    }
    if (!parcel.ReadString(doc->tmpFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read tmpFileUri failed");
        delete doc;
        return nullptr;
    }
    if (!parcel.ReadString(doc->oriFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read oriFileUri failed");
        delete doc;
        return nullptr;
    }
    if (!parcel.ReadString(doc->snapshotUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read snapshotUri failed");
        delete doc;
        return nullptr;
    }
    if (!parcel.ReadString(doc->nativeFileUri_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read nativeFileUri failed");
        delete doc;
        return nullptr;
    }
    int32_t operateTypeValue = 0;
    if (!parcel.ReadInt32(operateTypeValue)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read operateType failed");
        delete doc;
        return nullptr;
    }
    if (operateTypeValue < 0 || operateTypeValue > static_cast<int32_t>(OperateType::EDIT)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "invalid operateTypeValue: %{public}d", operateTypeValue);
        delete doc;
        return nullptr;
    }
    doc->operateType_ = static_cast<OperateType>(operateTypeValue);
    if (!parcel.ReadString(doc->documentId_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "read documentId failed");
        delete doc;
        return nullptr;
    }
    // documentId crosses the process boundary here and is later used as a sandbox
    // subdirectory name (GenerateTempPath); reject anything that is not a
    // GenRandomUuid-format UUID to block path traversal from a malicious caller.
    if (!SystemUtils::IsValidUuidFormat(doc->documentId_)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DOCUMENT, "invalid documentId format");
        delete doc;
        return nullptr;
    }
    return doc;
}

std::string ObjectEditorDocument::GetDocumentId() const
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    return documentId_;
}

void ObjectEditorDocument::SetDocumentId(const std::string &documentId)
{
    std::lock_guard<std::recursive_mutex> lock(docMutex_);
    documentId_ = documentId;
}
// LCOV_EXCL_STOP
} // namespace ObjectEditor
} // namespace OHOS