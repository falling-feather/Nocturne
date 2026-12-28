#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
using Json=nlohmann::json;
using Clock=std::chrono::steady_clock;
constexpr size_t MaxBytes=16*1024*1024;
constexpr size_t MaxRequests=128;
enum class Kind { Input, Output, InputEnd, WorkerEnd, Invalid };
struct Event {Kind kind;std::string bytes;};

// Only protocol frames are retained. Both pipe readers block in the kernel;
// the main loop sleeps until input, a reply, or the worker idle deadline.
class Events {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Event> events;
    size_t bytes=0;
    bool stopping=false;
public:
    bool push(Event event) {
        std::unique_lock lock(mutex);
        changed.wait(lock,[&]{return stopping||(events.size()<MaxRequests&&bytes+event.bytes.size()<=MaxBytes);});
        if(stopping)return false;
        bytes+=event.bytes.size();events.push_back(std::move(event));changed.notify_all();return true;
    }
    std::optional<Event> next(std::optional<Clock::time_point> deadline) {
        std::unique_lock lock(mutex);
        if(deadline)changed.wait_until(lock,*deadline,[&]{return !events.empty()||stopping;});
        else changed.wait(lock,[&]{return !events.empty()||stopping;});
        if(events.empty())return {};
        auto result=std::move(events.front());events.pop_front();bytes-=result.bytes.size();changed.notify_all();return result;
    }
    void stop(){std::lock_guard lock(mutex);stopping=true;changed.notify_all();}
};

void readPipe(HANDLE pipe,Events& events,Kind kind) {
    char chunk[4096];DWORD count=0;std::string frame;
    while(ReadFile(pipe,chunk,sizeof(chunk),&count,nullptr)&&count) {
        for(DWORD i=0;i<count;++i) {
            if(chunk[i]=='\n') {
                if(!events.push({kind,std::move(frame)}))return;
                frame={};
            } else {
                frame+=chunk[i];
                if(frame.size()>MaxBytes){events.push({Kind::Invalid,{}});return;}
            }
        }
    }
}
bool writePipe(HANDLE pipe,const std::string& bytes) {
    size_t offset=0;
    while(offset<bytes.size()) {
        DWORD written=0;
        if(!WriteFile(pipe,bytes.data()+offset,DWORD(bytes.size()-offset),&written,nullptr)||!written)return false;
        offset+=written;
    }
    return true;
}
std::wstring quoted(const std::wstring& value) {
    std::wstring result=L"\"";size_t slashes=0;
    for(auto c:value) {
        if(c==L'\\'){++slashes;continue;}
        result.append(c==L'"'?slashes*2+1:slashes,L'\\');slashes=0;result+=c;
    }
    result.append(slashes*2,L'\\');return result+L'"';
}

class Worker {
    Events& m_events;
    HANDLE m_process=nullptr,m_input=nullptr;
    std::thread m_reader;
public:
    explicit Worker(Events& events):m_events(events){}
    ~Worker(){closeInput();join();}
    bool active()const{return m_process!=nullptr;}
    bool start(const std::filesystem::path& executable,const std::vector<std::wstring>& args) {
        SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
        HANDLE input=nullptr,output=nullptr,readOutput=nullptr;
        auto cleanup=[&]{for(auto handle:{input,output,readOutput,m_input})if(handle)CloseHandle(handle);m_input=nullptr;};
        if(!CreatePipe(&input,&m_input,&security,0)||!CreatePipe(&readOutput,&output,&security,0)){cleanup();return false;}
        SetHandleInformation(m_input,HANDLE_FLAG_INHERIT,0);SetHandleInformation(readOutput,HANDLE_FLAG_INHERIT,0);
        HANDLE diagnostic=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr);
        if(diagnostic==INVALID_HANDLE_VALUE){cleanup();return false;}
        STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);
        startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;startup.StartupInfo.wShowWindow=SW_HIDE;
        startup.StartupInfo.hStdInput=input;startup.StartupInfo.hStdOutput=output;startup.StartupInfo.hStdError=diagnostic;
        SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);std::vector<unsigned char> attributes(size);
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&size)){CloseHandle(diagnostic);cleanup();return false;}
        HANDLE inherited[]{input,output,diagnostic};
        const bool listed=UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof(inherited),nullptr,nullptr);
        auto command=quoted(executable.wstring());for(const auto& arg:args)command+=L' '+quoted(arg);
        PROCESS_INFORMATION process{};
        const bool started=listed&&CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,TRUE,
            CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,executable.parent_path().c_str(),&startup.StartupInfo,&process);
        DeleteProcThreadAttributeList(startup.lpAttributeList);CloseHandle(input);input=nullptr;CloseHandle(output);output=nullptr;CloseHandle(diagnostic);
        if(!started){cleanup();return false;}
        CloseHandle(process.hThread);m_process=process.hProcess;
        m_reader=std::thread([this,readOutput]{
            readPipe(readOutput,m_events,Kind::Output);CloseHandle(readOutput);
            WaitForSingleObject(m_process,INFINITE);m_events.push({Kind::WorkerEnd,{}});
        });
        return true;
    }
    bool send(const std::string& line){return m_input&&writePipe(m_input,line+'\n');}
    void closeInput(){if(m_input){CloseHandle(m_input);m_input=nullptr;}}
    void join(){if(m_reader.joinable())m_reader.join();if(m_process){CloseHandle(m_process);m_process=nullptr;}}
};

class Bridge {
    struct Request {std::string bytes;Json object;};
    Events m_events;
    Worker m_worker{m_events};
    std::filesystem::path m_executable;
    std::vector<std::wstring> m_arguments;
    std::thread m_input;
    std::atomic<HANDLE> m_inputThread{nullptr};
    std::deque<Request> m_queue;
    size_t m_queueBytes=0;
    std::optional<Request> m_current;
    std::optional<Clock::time_point> m_deadline;
    Json m_initialize;
    bool m_initialized=false,m_bootstrap=false,m_stopping=false,m_eof=false,m_failed=false;
    int m_idleMs=5000;
public:
    Bridge(std::filesystem::path executable,std::vector<std::wstring> args)
        :m_executable(std::move(executable)),m_arguments(std::move(args)) {
        wchar_t gate[8]{},idle[16]{};
        if(GetEnvironmentVariableW(L"NOCTURNE_ALLOW_TEST_PROFILE",gate,8)&&std::wstring(gate)==L"1"
            &&GetEnvironmentVariableW(L"NOCTURNE_MCP_IDLE_MS",idle,16)) {
            const int ms=_wtoi(idle);if(ms>=100&&ms<=60000)m_idleMs=ms;
        }
        m_input=std::thread([this]{
            m_inputThread=OpenThread(THREAD_TERMINATE,FALSE,GetCurrentThreadId());
            readPipe(GetStdHandle(STD_INPUT_HANDLE),m_events,Kind::Input);
            m_events.push({Kind::InputEnd,{}});
            if(auto handle=m_inputThread.exchange(nullptr))CloseHandle(handle);
        });
    }
    ~Bridge() {
        m_events.stop();if(auto handle=m_inputThread.load())CancelSynchronousIo(handle);
        if(m_input.joinable())m_input.join();
        m_worker.closeInput();m_worker.join();
    }
    int run() {
        while(true) {
            auto event=m_events.next(m_deadline);
            if(!event){stopWorker();continue;}
            switch(event->kind) {
            case Kind::Input:receive(std::move(event->bytes));break;
            case Kind::Output:receivedReply(event->bytes);break;
            case Kind::InputEnd:m_eof=true;advance();break;
            case Kind::WorkerEnd:
                if(m_current)failCurrent();
                m_worker.join();m_stopping=false;m_bootstrap=false;advance();break;
            case Kind::Invalid:
                failTransport();break;
            }
            if((m_eof||m_failed)&&!m_worker.active()&&!m_current&&m_queue.empty())break;
        }
        return m_failed?2:0;
    }
private:
    void failTransport() {
        reply({{"jsonrpc","2.0"},{"id",nullptr},{"error",{{"code",-32600},{"message","MCP transport capacity exceeded."}}}});
        m_failed=true;m_eof=true;m_queue.clear();m_queueBytes=0;stopWorker();
    }
    static bool initialization(const Json& object) {
        return object.is_object()&&object.contains("method")&&object["method"].is_string()&&object["method"]=="initialize";
    }
    void reply(const Json& response) {
        if(!writePipe(GetStdHandle(STD_OUTPUT_HANDLE),response.dump()+'\n')) {
            m_failed=true;m_eof=true;m_queue.clear();m_queueBytes=0;stopWorker();
        }
    }
    void receive(std::string bytes) {
        if(m_failed)return;
        auto object=Json::parse(bytes,nullptr,false);
        if(object.is_object()&&!object.contains("id"))return; // Legacy server ignores notifications.
        if(bytes.find_first_not_of(" \r\t")==std::string::npos)return;
        if(m_queue.size()>=MaxRequests||m_queueBytes+bytes.size()>MaxBytes) {
            failTransport();return;
        }
        m_queueBytes+=bytes.size();m_queue.push_back({std::move(bytes),std::move(object)});advance();
    }
    void failCurrent() {
        if(!m_current)return;
        Json id=nullptr;if(m_current->object.is_object()&&m_current->object.contains("id"))id=m_current->object["id"];
        m_current.reset();
        // The server may have committed before it failed. Never replay a sent
        // operation automatically, even if it was waiting for its response.
        reply({{"jsonrpc","2.0"},{"id",id},{"error",{{"code",-32603},
            {"message","Nocturne worker stopped. A sent operation was not retried; check its result before submitting it again."}}}});
    }
    void sendCurrent(){if(m_current&&!m_worker.send(m_current->bytes)){failCurrent();stopWorker();}}
    void advance() {
        if(m_current||m_stopping)return;
        if(m_queue.empty()) {
            if(m_eof||m_failed)stopWorker();
            else if(m_worker.active())m_deadline=Clock::now()+std::chrono::milliseconds(m_idleMs);
            return;
        }
        m_deadline.reset();m_current=std::move(m_queue.front());m_queue.pop_front();m_queueBytes-=m_current->bytes.size();
        if(!m_worker.active()) {
            if(!m_worker.start(m_executable,m_arguments)){failCurrent();advance();return;}
            const bool initialize=initialization(m_current->object);
            if(m_initialized&&!initialize) {
                m_bootstrap=true;auto request=m_initialize;request["id"]="nocturne-worker-bootstrap";
                if(!m_worker.send(request.dump())){failCurrent();stopWorker();}
            } else sendCurrent();
        } else sendCurrent();
    }
    void stopWorker() {
        m_deadline.reset();
        if(m_current&&!m_failed)return;
        if(m_worker.active()){m_stopping=true;m_worker.closeInput();}
    }
    void receivedReply(const std::string& line) {
        auto response=Json::parse(line,nullptr,false);
        if(!response.is_object()){failCurrent();stopWorker();return;}
        if(m_bootstrap) {
            m_bootstrap=false;
            if(response.contains("error")){failCurrent();stopWorker();}else sendCurrent();
            return;
        }
        if(!m_current)return;
        if(initialization(m_current->object)&&response.contains("result")) {
            m_initialized=true;m_initialize=m_current->object;
        }
        m_current.reset();reply(response);advance();
    }
};
}

int WINAPI WinMain(HINSTANCE,HINSTANCE,LPSTR,int) {
    int count=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!argv)return 2;
    std::vector<std::wstring> args;bool mcp=false;
    for(int i=1;i<count;++i){args.emplace_back(argv[i]);mcp|=args.back()==L"--mcp";}LocalFree(argv);
    if(!mcp)return 2;
    wchar_t filename[32768]{};const auto length=GetModuleFileNameW(nullptr,filename,32768);
    if(!length||length>=32768)return 2;
    try {
        Bridge bridge(std::filesystem::path(filename).parent_path()/L"Nocturne.exe",std::move(args));
        return bridge.run();
    } catch(...) { return 2; }
}
