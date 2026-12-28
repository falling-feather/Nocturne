#include "StyleFiles.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QSet>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <objidl.h>
#include <windows.h>
#define CINTERFACE
#define COBJMACROS
#include "WebView2.h"
#include <functional>

namespace {
template <class I, class V, class... A> struct Callback {
  I iface;
  ULONG references = 1;
  GUID iid{};
  std::function<HRESULT(A...)> function;
  Callback(const wchar_t *id, std::function<HRESULT(A...)> value)
      : function(std::move(value)) {
    IIDFromString(id, &iid);
    iface.lpVtbl = &table;
  }
  static Callback *owner(I *p) { return reinterpret_cast<Callback *>(p); }
  static HRESULT STDMETHODCALLTYPE query(I *self, REFIID id, void **out) {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, owner(self)->iid)) {
      *out = self;
      add(self);
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  static ULONG STDMETHODCALLTYPE add(I *self) {
    return ++owner(self)->references;
  }
  static ULONG STDMETHODCALLTYPE release(I *self) {
    auto p = owner(self);
    auto left = --p->references;
    if (!left)
      delete p;
    return left;
  }
  static HRESULT STDMETHODCALLTYPE invoke(I *self, A... args) {
    return owner(self)->function(args...);
  }
  static V table;
};
template <class I, class V, class... A>
V Callback<I, V, A...>::table = {query, add, release, invoke};
using EnvHandler =
    Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
             ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandlerVtbl,
             HRESULT, ICoreWebView2Environment *>;
using ControllerHandler =
    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
             ICoreWebView2CreateCoreWebView2ControllerCompletedHandlerVtbl,
             HRESULT, ICoreWebView2Controller *>;
using NavigationHandler =
    Callback<ICoreWebView2NavigationCompletedEventHandler,
             ICoreWebView2NavigationCompletedEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2NavigationCompletedEventArgs *>;
using StartingHandler =
    Callback<ICoreWebView2NavigationStartingEventHandler,
             ICoreWebView2NavigationStartingEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2NavigationStartingEventArgs *>;
using ResourceHandler =
    Callback<ICoreWebView2WebResourceRequestedEventHandler,
             ICoreWebView2WebResourceRequestedEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2WebResourceRequestedEventArgs *>;
using PermissionHandler =
    Callback<ICoreWebView2PermissionRequestedEventHandler,
             ICoreWebView2PermissionRequestedEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2PermissionRequestedEventArgs *>;
using WindowHandler =
    Callback<ICoreWebView2NewWindowRequestedEventHandler,
             ICoreWebView2NewWindowRequestedEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2NewWindowRequestedEventArgs *>;
using DownloadHandler =
    Callback<ICoreWebView2DownloadStartingEventHandler,
             ICoreWebView2DownloadStartingEventHandlerVtbl, ICoreWebView2 *,
             ICoreWebView2DownloadStartingEventArgs *>;
using CaptureHandler =
    Callback<ICoreWebView2CapturePreviewCompletedHandler,
             ICoreWebView2CapturePreviewCompletedHandlerVtbl, HRESULT>;
using ScriptHandler =
    Callback<ICoreWebView2ExecuteScriptCompletedHandler,
             ICoreWebView2ExecuteScriptCompletedHandlerVtbl, HRESULT, LPCWSTR>;
struct State {
  QApplication *app = nullptr;
  QWidget *widget = nullptr;
  HWND parent = nullptr;
  ICoreWebView2Environment *env = nullptr;
  ICoreWebView2Controller *controller = nullptr;
  ICoreWebView2 *view = nullptr;
  IStream *stream = nullptr;
  QString snapshot, root, entry;
  bool closing = false, ready = false, pdf=false;
} state;
const QString origin = "https://nocturne-preview.example/";
void event(const QString &type, const QJsonObject &values = {}) {
  auto object = values;
  object.insert("event", type);
  QTextStream(stdout) << QJsonDocument(object).toJson(QJsonDocument::Compact)
                      << Qt::endl;
}
void stop(int code = 0) {
  if (state.closing)
    return;
  state.closing = true;
  QTimer::singleShot(0, state.app, [code] {
    if (state.controller)
      ICoreWebView2Controller_Close(state.controller);
    if (state.view)
      ICoreWebView2_Release(state.view);
    if (state.controller)
      ICoreWebView2Controller_Release(state.controller);
    if (state.env)
      ICoreWebView2Environment_Release(state.env);
    if (state.stream) {
      state.stream->Release();
      state.stream = nullptr;
    }
    state.app->exit(code);
  });
}
bool check(HRESULT hr, const QString &operation) {
  if (SUCCEEDED(hr))
    return true;
  event("error",
        {{"message",
          operation + QStringLiteral("失败（0x%1）。请检查 WebView2 运行时。")
                          .arg(quint32(hr), 0, 16)}});
  stop(1);
  return false;
}
bool local(const QString &uri) {
  if(state.pdf){
    const QUrl url(uri);
    return url.isLocalFile()&&QDir::cleanPath(url.toLocalFile()).compare(QDir(state.root).filePath(state.entry),Qt::CaseInsensitive)==0;
  }
  return uri.startsWith(origin, Qt::CaseInsensitive);
}
void capture() {
  if (state.closing || !state.ready || state.stream || state.snapshot.isEmpty())
    return;
  if (!check(CreateStreamOnHGlobal(nullptr, TRUE, &state.stream),
             QStringLiteral("截图缓存")))
    return;
  auto callback = new CaptureHandler(
      L"{697e05e9-3d8f-45fa-96f4-8ffe1ededaf5}", [](HRESULT hr) {
        if (state.closing || !state.stream) return S_OK;
        if (!check(hr, QStringLiteral("网页截图")))
          return S_OK;
        STATSTG stat{};
        state.stream->Stat(&stat, STATFLAG_NONAME);
        LARGE_INTEGER zero{};
        state.stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        if (stat.cbSize.QuadPart > 16 * 1024 * 1024) {
          event("error", {{"message", QStringLiteral("预览截图过大。")}});
          state.stream->Release();
          state.stream = nullptr;
          return S_OK;
        }
        QByteArray bytes(qsizetype(stat.cbSize.QuadPart), Qt::Uninitialized);
        ULONG read = 0;
        state.stream->Read(bytes.data(), ULONG(bytes.size()), &read);
        state.stream->Release();
        state.stream = nullptr;
        QFile file(state.snapshot);
        if (file.open(QIODevice::WriteOnly) &&
            file.write(bytes) == bytes.size())
          event("snapshot", {{"path", state.snapshot}});
        else
          event("error", {{"message", QStringLiteral("无法保存网页缩略图。")}});
        return S_OK;
      });
  check(ICoreWebView2_CapturePreview(
            state.view, COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
            state.stream, &callback->iface),
        QStringLiteral("网页截图"));
  callback->iface.lpVtbl->Release(&callback->iface);
}
void probe() {
  if (!state.ready ||
      qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") != 1)
    return;
  auto callback = new ScriptHandler(
      L"{49511172-cc67-4bca-9923-137112f4c4cc}", [](HRESULT hr, LPCWSTR json) {
        if (check(hr, "probe")) {
          auto doc =
              QJsonDocument::fromJson(QString::fromWCharArray(json).toUtf8());
          event("probe", {{"result", doc.object()}});
        }
        return S_OK;
      });
  const wchar_t *script = state.pdf?LR"JS((()=>({kind:'pdf',uri:location.href,embedded:[...document.querySelectorAll('embed')].some(e=>e.type.includes('pdf')),width:innerWidth,height:innerHeight}))())JS":
      LR"JS((()=>{const save=document.querySelector('#saveMoment');save?.click();document.querySelector('[data-filter="coast"]')?.click();document.querySelector('[data-destination="moonbay"]')?.click();return {title:document.title,images:[...document.images].every(i=>i.complete&&i.naturalWidth>0),saved:save?.getAttribute('aria-pressed')==='true',filtered:document.querySelector('[data-category="forest"]')?.hidden===true,detail:document.querySelector('#destinationDialog')?.open===true,width:innerWidth,grid:getComputedStyle(document.querySelector('.destinations')).display==='grid'};})())JS";
  check(ICoreWebView2_ExecuteScript(state.view, script, &callback->iface),
        "probe dispatch");
  callback->iface.lpVtbl->Release(&callback->iface);
}
void configure(ICoreWebView2Controller *controller) {
  state.controller = controller;
  ICoreWebView2Controller_AddRef(controller);
  if (!check(ICoreWebView2Controller_get_CoreWebView2(controller, &state.view),
             "WebView"))
    return;
  GUID id{};
  ICoreWebView2Settings *settings = nullptr;
  ICoreWebView2_get_Settings(state.view, &settings);
  ICoreWebView2Settings_put_AreDefaultContextMenusEnabled(settings, FALSE);
  ICoreWebView2Settings_put_AreDevToolsEnabled(settings, FALSE);
  ICoreWebView2Settings_put_AreDefaultScriptDialogsEnabled(settings, FALSE);
  ICoreWebView2Settings_put_AreHostObjectsAllowed(settings, FALSE);
  ICoreWebView2Settings_put_IsStatusBarEnabled(settings, FALSE);
  if(state.pdf){
    GUID pdfSettingsId{};IIDFromString(L"{488dc902-35ef-42d2-bc7d-94b65c4bc49c}",&pdfSettingsId);
    ICoreWebView2Settings7* pdfSettings=nullptr;
    if(SUCCEEDED(ICoreWebView2Settings_QueryInterface(settings,pdfSettingsId,reinterpret_cast<void**>(&pdfSettings)))){
      ICoreWebView2Settings7_put_HiddenPdfToolbarItems(pdfSettings,COREWEBVIEW2_PDF_TOOLBAR_ITEMS(
        COREWEBVIEW2_PDF_TOOLBAR_ITEMS_SAVE|COREWEBVIEW2_PDF_TOOLBAR_ITEMS_SAVE_AS|COREWEBVIEW2_PDF_TOOLBAR_ITEMS_PRINT));
      ICoreWebView2Settings7_Release(pdfSettings);
    }
  }
  ICoreWebView2Settings_Release(settings);
  EventRegistrationToken token{};
  auto starting = new StartingHandler(
      L"{9adbe429-f36d-432b-9ddc-f8881fbd76e3}",
      [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
        LPWSTR uri = nullptr;
        ICoreWebView2NavigationStartingEventArgs_get_Uri(args, &uri);
        if (!local(QString::fromWCharArray(uri)))
          ICoreWebView2NavigationStartingEventArgs_put_Cancel(args, TRUE);
        CoTaskMemFree(uri);
        return S_OK;
      });
  ICoreWebView2_add_NavigationStarting(state.view, &starting->iface, &token);
  starting->iface.lpVtbl->Release(&starting->iface);
  ICoreWebView2_AddWebResourceRequestedFilter(
      state.view, L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  auto resources = new ResourceHandler(
      L"{ab00b74c-15f1-4646-80e8-e76341d25d71}",
      [](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) {
        ICoreWebView2WebResourceRequest *request = nullptr;
        ICoreWebView2WebResourceRequestedEventArgs_get_Request(args, &request);
        LPWSTR address = nullptr, method = nullptr;
        ICoreWebView2WebResourceRequest_get_Uri(request, &address);
        ICoreWebView2WebResourceRequest_get_Method(request, &method);
        const QString uri = QString::fromWCharArray(address),
                      verb = QString::fromWCharArray(method);
        CoTaskMemFree(address);
        CoTaskMemFree(method);
        ICoreWebView2WebResourceRequest_Release(request);
        const QString relative = QUrl(uri).path(QUrl::FullyDecoded).mid(1);
        if(state.pdf&&local(uri)&&(verb=="GET"||verb=="HEAD"))return S_OK;
        const QString path =
            !state.pdf&&local(uri) ? StyleFiles::resolve(state.root, relative) : QString();
        const QSet<QString> extensions = {"html",  "htm",  "css", "js",  "mjs",
                                          "json",  "txt",  "svg", "png", "jpg",
                                          "jpeg",  "webp", "gif", "ico", "woff",
                                          "woff2", "ttf",  "otf", "wasm"};
        QFile file(path);
        bool allowed =
            !path.isEmpty() && (verb == "GET" || verb == "HEAD") &&
            extensions.contains(QFileInfo(path).suffix().toLower()) &&
            file.size() <= 8 * 1024 * 1024 && file.open(QIODevice::ReadOnly);
        IStream *stream = nullptr;
        QString headers = "Content-Type: text/plain\r\n";
        if (allowed) {
          const auto bytes = verb == "HEAD" ? QByteArray() : file.readAll();
          if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) {
            ULONG written = 0;
            stream->Write(bytes.constData(), ULONG(bytes.size()), &written);
            LARGE_INTEGER start{};
            stream->Seek(start, STREAM_SEEK_SET, nullptr);
            headers =
                "Content-Type: " +
                QMimeDatabase().mimeTypeForFile(path).name() +
                "\r\nContent-Security-Policy: default-src 'self' data: blob:; "
                "script-src 'self' 'unsafe-inline' 'unsafe-eval'; style-src "
                "'self' 'unsafe-inline'; connect-src 'self'; img-src 'self' "
                "data:; object-src 'none'; base-uri 'none'; form-action "
                "'none'\r\nX-Content-Type-Options: nosniff\r\n";
          } else
            allowed = false;
        }
        ICoreWebView2WebResourceResponse *response = nullptr;
        const auto wide = headers.toStdWString();
        if (SUCCEEDED(ICoreWebView2Environment_CreateWebResourceResponse(
                state.env, stream, allowed ? 200 : 403,
                allowed ? L"OK" : L"Local preview only", wide.c_str(),
                &response))) {
          ICoreWebView2WebResourceRequestedEventArgs_put_Response(args,
                                                                  response);
          ICoreWebView2WebResourceResponse_Release(response);
        }
        if (stream)
          stream->Release();
        return S_OK;
      });
  ICoreWebView2_add_WebResourceRequested(state.view, &resources->iface, &token);
  resources->iface.lpVtbl->Release(&resources->iface);
  auto permission = new PermissionHandler(
      L"{15e1c6a3-c72a-4df3-91d7-d097fbec6bfd}",
      [](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) {
        ICoreWebView2PermissionRequestedEventArgs_put_State(
            args, COREWEBVIEW2_PERMISSION_STATE_DENY);
        return S_OK;
      });
  ICoreWebView2_add_PermissionRequested(state.view, &permission->iface, &token);
  permission->iface.lpVtbl->Release(&permission->iface);
  auto window = new WindowHandler(
      L"{d4c185fe-c81c-4989-97af-2d3fa7ab5651}",
      [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
        ICoreWebView2NewWindowRequestedEventArgs_put_Handled(args, TRUE);
        return S_OK;
      });
  ICoreWebView2_add_NewWindowRequested(state.view, &window->iface, &token);
  window->iface.lpVtbl->Release(&window->iface);
  IIDFromString(L"{20d02d59-6df2-42dc-bd06-f98a694b1302}", &id);
  ICoreWebView2_4 *downloads = nullptr;
  if (SUCCEEDED(ICoreWebView2_QueryInterface(
          state.view, id, reinterpret_cast<void **>(&downloads)))) {
    auto download = new DownloadHandler(
        L"{efedc989-c396-41ca-83f7-07f845a55724}",
        [](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) {
          ICoreWebView2DownloadStartingEventArgs_put_Cancel(args, TRUE);
          return S_OK;
        });
    ICoreWebView2_4_add_DownloadStarting(downloads, &download->iface, &token);
    download->iface.lpVtbl->Release(&download->iface);
    ICoreWebView2_4_Release(downloads);
  }
  auto navigation = new NavigationHandler(
      L"{d33a35bf-1c49-4f98-93ab-006e0533fe1c}",
      [](ICoreWebView2 *view, ICoreWebView2NavigationCompletedEventArgs *args) {
        if (state.closing) return S_OK;
        BOOL success = FALSE;
        ICoreWebView2NavigationCompletedEventArgs_get_IsSuccess(args, &success);
        if (success) {
          state.ready = true;
          UINT32 browserPid = 0;
          ICoreWebView2_get_BrowserProcessId(view, &browserPid);
          event("ready", {{"browserPid", qint64(browserPid)}});
          QTimer::singleShot(200, state.app, [] { capture(); });
        } else
          event("error",
                {{"message",
                  QStringLiteral("页面未能加载，请检查入口与相对资源路径。")}});
        return S_OK;
      });
  ICoreWebView2_add_NavigationCompleted(state.view, &navigation->iface, &token);
  navigation->iface.lpVtbl->Release(&navigation->iface);
  ICoreWebView2Controller_put_IsVisible(controller, TRUE);
  RECT rect{};
  GetClientRect(reinterpret_cast<HWND>(state.widget->winId()), &rect);
  ICoreWebView2Controller_put_Bounds(controller, rect);
  const auto uri =
      (state.pdf?QUrl::fromLocalFile(QDir(state.root).filePath(state.entry)).toString(QUrl::FullyEncoded)
                :origin + QString::fromLatin1(QUrl::toPercentEncoding(state.entry, "/")))
          .toStdWString();
  check(ICoreWebView2_Navigate(state.view, uri.c_str()),
        QStringLiteral("网页加载"));
}
} // namespace
int main(int argc, char **argv) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  QApplication app(argc, argv);
  state.app = &app;
  const auto args = app.arguments();
  auto value = [&](const QString &key) {
    const int pos = args.indexOf(key);
    return pos > 0 && pos + 1 < args.size() ? args[pos + 1] : QString();
  };
  state.parent =
      reinterpret_cast<HWND>(quintptr(value("--parent").toULongLong()));
  DWORD owner = 0;
  if (!IsWindow(state.parent))
    return 2;
  GetWindowThreadProcessId(state.parent, &owner);
  if (owner != value("--owner").toUInt())
    return 2;
  state.root = QFileInfo(value("--root")).canonicalFilePath();
  state.entry = value("--entry");
  state.pdf=args.contains("--pdf");
  state.snapshot = value("--snapshot");
  const auto entry =
      QFileInfo(QDir(state.root).filePath(state.entry)).canonicalFilePath();
  if (state.root.isEmpty() ||
      !entry.startsWith(state.root + "/", Qt::CaseInsensitive) ||
      QDir::isAbsolutePath(state.entry) ||
      state.entry.split('/').contains(".."))
    return 2;
  if(state.pdf){
    QFile pdf(StyleFiles::resolve(state.root,state.entry));
    if(pdf.size()>128*1024*1024||!pdf.open(QIODevice::ReadOnly)||!pdf.peek(1024).contains("%PDF-"))return 2;
  }
  QWidget host;
  host.setWindowFlag(Qt::FramelessWindowHint);
  host.setAttribute(Qt::WA_NativeWindow);
  state.widget = &host;
  const auto hwnd = reinterpret_cast<HWND>(host.winId());
  SetParent(hwnd, state.parent);
  SetWindowLongPtr(hwnd, GWL_STYLE,
                   WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
  RECT parentRect{};
  GetClientRect(state.parent, &parentRect);
  SetWindowPos(hwnd, nullptr, 0, 0, parentRect.right, parentRect.bottom,
               SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED |
                   SWP_SHOWWINDOW);
  const auto dll = QDir(app.applicationDirPath())
                       .filePath("WebView2Loader.dll")
                       .toStdWString();
  HMODULE loader = LoadLibraryW(dll.c_str());
  using Create = HRESULT(STDAPICALLTYPE *)(
      PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *,
      ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
  auto create = loader
                    ? reinterpret_cast<Create>(GetProcAddress(
                          loader, "CreateCoreWebView2EnvironmentWithOptions"))
                    : nullptr;
  if (!create) {
    event("error",
          {{"message",
            QStringLiteral("缺少 WebView2Loader.dll，请使用完整分发包。")}});
    return 2;
  }
  auto callback = new EnvHandler(
      L"{4e8a3389-c9d8-4bd2-b6b5-124fee6cc14d}",
      [hwnd](HRESULT hr, ICoreWebView2Environment *env) {
        if (state.closing) return S_OK;
        if (!check(hr, QStringLiteral("WebView2 初始化")))
          return S_OK;
        state.env = env;
        ICoreWebView2Environment_AddRef(env);
        auto controller = new ControllerHandler(
            L"{6c4819f3-c9b7-4260-8127-c9f5bde7f68c}",
            [](HRESULT hr, ICoreWebView2Controller *controller) {
              if (state.closing) return S_OK;
              if (check(hr, QStringLiteral("预览窗口创建")))
                configure(controller);
              return S_OK;
            });
        check(ICoreWebView2Environment_CreateCoreWebView2Controller(
                  env, hwnd, &controller->iface),
              QStringLiteral("预览窗口创建"));
        controller->iface.lpVtbl->Release(&controller->iface);
        return S_OK;
      });
  const auto profile = value("--profile").toStdWString();
  check(create(nullptr, profile.c_str(), nullptr, &callback->iface),
        QStringLiteral("WebView2 初始化"));
  callback->iface.lpVtbl->Release(&callback->iface);
  QTimer timer;
  QByteArray pending;
  int lastWidth=-1,lastHeight=-1;
  bool controllerBoundsReady=false;
  QObject::connect(&timer, &QTimer::timeout, &app, [&] {
    if (state.closing) return;
    if (!IsWindow(state.parent)) {
      stop();
      return;
    }
    RECT rect{};
    GetClientRect(state.parent, &rect);
    const bool resized=rect.right!=lastWidth||rect.bottom!=lastHeight;
    if(resized){
      lastWidth=rect.right;lastHeight=rect.bottom;
      SetWindowPos(hwnd, nullptr, 0, 0, rect.right, rect.bottom,
                   SWP_NOACTIVATE | SWP_NOZORDER);
    }
    if (state.controller&&(resized||!controllerBoundsReady)) {
      GetClientRect(hwnd, &rect);
      ICoreWebView2Controller_put_Bounds(state.controller, rect);
      controllerBoundsReady=true;
    }
    DWORD available = 0;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) {
      stop();
      return;
    }
    if (available) {
      char buffer[2048];
      DWORD read = 0;
      if (ReadFile(input, buffer, qMin<DWORD>(available, sizeof(buffer)), &read,
                   nullptr))
        pending.append(buffer, int(read));
    }
    while (pending.contains('\n')) {
      const auto command = pending.left(pending.indexOf('\n')).trimmed();
      pending.remove(0, pending.indexOf('\n') + 1);
      if (command == "stop")
        stop();
      else if (command == "capture")
        capture();
      else if (command == "probe")
        probe();
    }
    if (pending.size() > 4096)
      stop(2);
  });
  timer.start(60);
  int code = app.exec();
  FreeLibrary(loader);
  CoUninitialize();
  return code;
}
