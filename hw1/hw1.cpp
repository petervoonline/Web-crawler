/* Peter Vo
 * CSCE 612
 * Fall 2026
 */
#include "pch.h"
using namespace std;

class Socket {
public:
	char* buf;
	int allocated_size;
	int cur_pos;
	Socket();
	~Socket();
	bool Read(SOCKET, int);
};

Socket::Socket() {
	buf = (char*)malloc(size_t(INITIAL_BUF_SIZE));
	if (buf == NULL) {
		printf("Memory allocation failed\n");
		exit(1);
	}
	allocated_size = INITIAL_BUF_SIZE;
	cur_pos = 0;
}

Socket::~Socket() {
	free(buf);
}

bool Socket::Read(SOCKET sock, int max_size) {
	if (allocated_size > (32 * 1024)) { // if old_buffer is larger than 32kb, delete and start again with INITIAL_BUFF_SIZE
		free(buf);
		buf = (char*)malloc(size_t(INITIAL_BUF_SIZE));
		if (buf == NULL) {
			printf("Memory allocation failed\n");
			exit(1);
		}
		allocated_size = INITIAL_BUF_SIZE;
	}
	int success = 0;
	cur_pos = 0;
	// printf("\tLoading... ");
	clock_t recv_start = clock();
	clock_t max_down_time = recv_start + 10 * CLOCKS_PER_SEC; // download time can't exceed a total of 10s, converted to clock ticks
	while (success == 0) {
		// Declaring an empty fd_set and reinserting sock into fd_set
		fd_set fd;
		FD_ZERO(&fd);
		FD_SET(sock, &fd);

		clock_t cur_time = clock();

		if (cur_time >= max_down_time) {
			//printf("failed with slow download\n");
			break; // slow download
		}

		clock_t timeout_val = max_down_time - cur_time;
		// Setting timeout to remaining time for download
		struct timeval timeout;
		timeout.tv_sec = timeout_val / CLOCKS_PER_SEC;
		timeout.tv_usec = 0;
		int select_ret = select(0, &fd, NULL, NULL, &timeout);

		if (select_ret > 0) {
			int bytes = recv(sock, buf + cur_pos, allocated_size - cur_pos, 0);
			if (bytes == SOCKET_ERROR) {
				//printf("failed with %d on recv\n", WSAGetLastError());
				break;
			}
			else if (bytes == 0) {
				buf[cur_pos] = '\0';
				success = 1;
				break;
			}
			else {
				cur_pos += bytes;
				if (cur_pos > max_size) {
					//printf("failed with exceeding max\n");
					break;
				}
				if (allocated_size - cur_pos < THRESHOLD) {
					int new_size = allocated_size * 2;
					char* temp_mem = (char*)realloc(buf, new_size);
					if (temp_mem == NULL) {
						printf("Memory reallocation failed\n");
						return false;
					}
					buf = temp_mem;
					allocated_size = new_size;
				}
			}
		}
		else {
			//printf("failed with %d\n", WSAGetLastError());
			break;
		}
	}
	clock_t recv_end = clock();

	// recv loop is broken by timeout or error
	if (!success) {
		return false;
	}

	if (strncmp(buf, "HTTP/", 5) != 0) {
		//printf("failed with non-HTTP header (does not begin with HTTP/)\n");
		return false;
	}
	//printf("done in %d ms with %d bytes\n", recv_end - recv_start, cur_pos);
	return true;
}

bool Download(Socket& r_sock, struct sockaddr_in& server, const char* host,
	const char* path, const char* method, int code_base, int max_size, bool is_page,
	int* out_status, int* out_bytes) {
	*out_status = 0;   // 0 = no valid HTTP response was ever received
	*out_bytes = 0;
	// Establishing the connection to server
	SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET) {
		printf("Failed to establish socket with %d\n", WSAGetLastError());
		return false;
	}

	/*if (is_page) {
		printf("\t* Connecting on page... ");
	}
	else {
		printf("\tConnecting on robots... ");
	}*/
	clock_t connect_start = clock();
	int connect_ret = connect(sock, (struct sockaddr*)&server, sizeof(server));
	if (connect_ret == SOCKET_ERROR) {
		//printf("failed with %d\n", WSAGetLastError());
		closesocket(sock);
		return false;
	}
	clock_t connect_end = clock();
	//printf("done in %d ms\n", connect_end - connect_start);

	// sending GET/HEAD request
	char send_request_buf[MAX_REQUEST_LEN + MAX_HOST_LEN + 100];
	sprintf(send_request_buf,
		"%s %s HTTP/1.0\r\n"
		"Host: %s\r\n"
		"User-agent: petervocrawler/1.3"
		"\r\nConnection: close\r\n\r\n", method, path, host);
	send(sock, send_request_buf, (int)strlen(send_request_buf), 0);

	// Receive loop
	if (!r_sock.Read(sock, max_size)) {
		closesocket(sock);
		return false;
	}

	// Verfiy header, status code
	//printf("\tVerifying header... ");
	int status_code;
	sscanf(r_sock.buf, "HTTP/%*s %d", &status_code);
	//printf("status code %d\n", status_code);

	*out_status = status_code;		// statis code for report
	*out_bytes = r_sock.cur_pos;	// bytes count of current url for report

	if (status_code >= (code_base + 100) || status_code < code_base) {
		closesocket(sock);
		return false;
	}
	closesocket(sock);
	return true;

}

class Crawler {
public:
	queue<char*> url_queue;	// shared queue of URLs
	set<DWORD> seenIPs;
	set<string> seenHosts;
	CRITICAL_SECTION cs_queue;
	CRITICAL_SECTION cs_ip;
	CRITICAL_SECTION cs_host;
	long extracted;			//E : number of extracted URLs from the queue
	long host_pass;			//H : number of URLs that have passed host uniqueness
	long dns_passed;		//D : number of successful DNS lookups
	long ip_passed;			//I : number of URLs that have passed IP uniqueness
	long robots_passed;		//R : number of URLs that have passed robots checks
	long url_crawled;		//C : number of successfully crawled URLs(those for which a full HTTP response was obtained)
	long links_found;		//L : total links found in thousands(use suffix K for Kilo)
	LONG64 bytes_download;	//bytes for robots + page, mbps
	long active_threads;
	long http_2xx, http_3xx, http_4xx, http_5xx, http_other;
	HANDLE quit_event;
	char* file_buf;
	Crawler();
	~Crawler();
	void ReadURLFile(const char* path);
	static void Run(LPVOID param);
	static void StatsRun(LPVOID param);
};

void Crawler::Run(LPVOID param) {
	Socket recv_sock; // reusing the Socket for all connections
	HTMLParserBase* parser = new HTMLParserBase;
	Crawler* crawler = (Crawler*)param;
	while (true) {
		EnterCriticalSection(&crawler->cs_queue);
		if (crawler->url_queue.empty()) {
			LeaveCriticalSection(&crawler->cs_queue);
			break;
		}
		char host[MAX_HOST_LEN];
		int port;
		char request[MAX_REQUEST_LEN];
		int host_bytes;
		char* url_cpy = crawler->url_queue.front();
		crawler->url_queue.pop();
		InterlockedIncrement(&crawler->extracted);
		LeaveCriticalSection(&crawler->cs_queue);
		
		// Fragment removal
		char* fragment_ptr = strchr(url_cpy, '#');
		if (fragment_ptr != NULL) {
			*fragment_ptr = '\0';
		}

		//printf("URL: %s\n", url_cpy);
		//printf("\tParsing URL... ");

		// check for valid http scheme
		if (strncmp(url_cpy, "http://", 7) != 0) {
			//printf("failed with invalid scheme\n");
			continue;
		}

		char* url_ptr = url_cpy + 7;
		int request_offset = strcspn(url_ptr, "/?");
		if ((int)strlen(url_ptr + request_offset) + 1 >= MAX_REQUEST_LEN) {
			printf(" Failed with invalid request length\n");
			continue;
		}
		host_bytes = request_offset;
		if (request_offset == strlen(url_ptr)) {
			strcpy(request, "/");
		}
		else {
			if (url_ptr[request_offset] == '?') {
				sprintf(request, "/%s", url_ptr + request_offset);
			}
			else {
				strcpy(request, url_ptr + request_offset);
			}
		}

		// extract port
		char* colon_ptr = (char*)memchr(url_ptr, ':', request_offset);
		if (colon_ptr == NULL) {
			port = 80;
		}
		else {
			host_bytes = colon_ptr - url_ptr;
			char* end_ptr;
			char* port_end = url_ptr + request_offset;
			port = strtol(colon_ptr + 1, &end_ptr, 10);
			if (port <= 0 || port > 65535 || port_end != end_ptr) {
				//printf("failed with invalid port\n");
				continue;
			}
		}
		if (host_bytes <= 0 || host_bytes >= MAX_HOST_LEN) {
			//printf("failed with invalid host length\n");
			continue;
		}

		// extract host
		strncpy(host, url_ptr, host_bytes);
		host[host_bytes] = '\0';
		//printf("host %s, port %d\n", host, port);

		// Uniqueness check on hostname
		EnterCriticalSection(&crawler->cs_host);
		auto host_result = crawler->seenHosts.insert(host);
		LeaveCriticalSection(&crawler->cs_host);
		if (host_result.second == true) {
			InterlockedIncrement(&crawler->host_pass);
		}
		else {
			//printf("\tChecking host uniqueness... failed\n");
			continue;
		}

		// DNS lookup 
		clock_t dns_start = clock();
		struct sockaddr_in server;
		server.sin_family = AF_INET;

		//printf("\tDoing DNS... ");
		DWORD ip = inet_addr(host);
		if (ip != INADDR_NONE) { // If host is already numerical IP
			server.sin_addr.s_addr = ip;
		}
		else { // If not, does DNS query
			struct hostent* lookup_ret = gethostbyname(host);
			if (lookup_ret == NULL) {
				//printf("failed with %d\n", WSAGetLastError());
				continue;
			}
			memcpy(&server.sin_addr, lookup_ret->h_addr, lookup_ret->h_length);
		}
		clock_t dns_end = clock();
		InterlockedIncrement(&crawler->dns_passed);
		server.sin_port = htons(port);
		char ip_str[IP_STR_LEN];
		strcpy(ip_str, inet_ntoa(server.sin_addr));
		//printf("done in %d ms, found %s\n", dns_end - dns_start, ip_str);

		// Uniqueness check on IP
		EnterCriticalSection(&crawler->cs_ip);
		auto ip_result = crawler->seenIPs.insert(server.sin_addr.s_addr);
		LeaveCriticalSection(&crawler->cs_ip);
		if (ip_result.second == true) {
			InterlockedIncrement(&crawler->ip_passed);
		}
		else {
			//printf("\tChecking IP uniqueness... failed\n");
			continue;
		}

		// Connecting on robots
		int robots_status, robots_bytes;
		if (!Download(recv_sock, server, host, "/robots.txt", "HEAD", 400, MAX_ROBOTS_SIZE, false, &robots_status, &robots_bytes)) {
			continue;
		}
		InterlockedIncrement(&crawler->robots_passed);
		InterlockedAdd64(&crawler->bytes_download, robots_bytes);

		// Connecting on the pages
		// parse html body if status code is 2xx
		int page_status, page_bytes;
		bool page_ok = Download(recv_sock, server, host, request, "GET", 200, MAX_PAGE_SIZE, true, &page_status, &page_bytes);

		if (page_status != 0) {   // 0 is no valid HTTP response received
			InterlockedAdd64(&crawler->bytes_download, page_bytes);
			if (page_status >= 200 && page_status < 300) {
				InterlockedIncrement(&crawler->http_2xx);
			}
			else if (page_status >= 300 && page_status < 400) {
				InterlockedIncrement(&crawler->http_3xx);
			}
			else if (page_status >= 400 && page_status < 500) {
				InterlockedIncrement(&crawler->http_4xx);
			}
			else if (page_status >= 500 && page_status < 600) {
				InterlockedIncrement(&crawler->http_5xx);
			}
			else {
				InterlockedIncrement(&crawler->http_other);
			}
		}

		if (page_ok) {
			InterlockedIncrement(&crawler->url_crawled);
			char* body = strstr(recv_sock.buf, "\r\n\r\n");
			if (body == NULL) {
				//printf("Failed with invalid header body\n");
				continue;
			}
			body += 4;
			int body_len = recv_sock.cur_pos - (int)(body - recv_sock.buf);
			clock_t parse_start = clock();
			int links;
			parser->Parse(body, body_len, url_cpy, (int)strlen(url_cpy), &links);
			clock_t parse_end = clock();
			if (links < 0) {
				links = 0;
			}
			InterlockedAdd(&crawler->links_found, links);
			//printf("\t+ Parsing page... done in %d ms with %d links\n", parse_end - parse_start, links);
		}
	}
	delete parser;
	InterlockedDecrement(&crawler->active_threads);
}

void Crawler::ReadURLFile(const char* path) {
	HANDLE h_file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL);
	// process errors
	if (h_file == INVALID_HANDLE_VALUE) {
		printf("CreateFile failed with %d\n", GetLastError());
		exit(1);
	}

	// get file size
	LARGE_INTEGER li_size;
	BOOL b_get_size = GetFileSizeEx(h_file, &li_size);
	// process errors
	if (b_get_size == 0)
	{
		printf("GetFileSizeEx error %d\n", GetLastError());
		exit(1);
	}

	// read file into a buffer
	int file_size = (DWORD)li_size.QuadPart;		// assumes file size is below 2GB; otherwise, an __int64 is needed
	DWORD bytes_read;
	// allocate buffer
	file_buf = new char[file_size + 1];
	// read into the buffer
	BOOL b_read = ReadFile(h_file, file_buf, file_size, &bytes_read, NULL);
	// process errors
	if (b_read == 0 || bytes_read != file_size)
	{
		printf("ReadFile failed with %d\n", GetLastError());
		exit(1);
	}

	// done with the file
	CloseHandle(h_file);

	file_buf[file_size] = '\0';
	printf("Opened %s with size %d\n", path, file_size);

	char* file_ptr = file_buf;
	int url_offset; //offset at the end of the url before the first seperators
	int separator_offset; //offset after the first seperators 
	// walking through the buffer and adding URLs to the queue
	while (true) {
		if (*file_ptr == '\0') {
			break;
		}
		char* url_start = file_ptr;
		url_offset = strcspn(file_ptr, "\r\n");
		file_ptr = file_ptr + url_offset;
		separator_offset = strspn(file_ptr, "\r\n");
		*file_ptr = '\0';		// setting '\0' at the end of each URL to seperate them
		file_ptr = file_ptr + separator_offset;

		if (url_offset >= MAX_URL_LEN) {
			printf("Failed invalid URL Length\n");
			continue;
		}
		url_queue.push(url_start);
	}
}

void Crawler::StatsRun(LPVOID param) {
	Crawler* crawler = (Crawler*)param;
	clock_t start_time = clock();
	clock_t prev_time = start_time;
	long prev_crawled = 0;
	LONG64 prev_bytes = 0;

	while (WaitForSingleObject(crawler->quit_event, 2000) == WAIT_TIMEOUT) {
		clock_t now = clock();
		int elapsed_sec = (int)((now - start_time) / CLOCKS_PER_SEC);

		// get the queue size per thread
		EnterCriticalSection(&crawler->cs_queue);
		long q_size = (long)crawler->url_queue.size();
		LeaveCriticalSection(&crawler->cs_queue);

		long extracted = crawler->extracted;
		long host_pass = crawler->host_pass;
		long dns_passed = crawler->dns_passed;
		long ip_passed = crawler->ip_passed;
		long robots_passed = crawler->robots_passed;
		long crawled = crawler->url_crawled;
		long links_found = crawler->links_found;
		LONG64 bytes_download = crawler->bytes_download;
		long active = crawler->active_threads;

		printf("[%3d] %4ld Q %6ld E %7ld H %6ld D %6ld I %5ld R %5ld C %5ld L %4ldK\n",elapsed_sec, active, q_size, extracted, host_pass, dns_passed,ip_passed, robots_passed, crawled, links_found / 1000);

		// deltas since the last print, for pps, Mbps
		double time_elapse = (double)(now - prev_time) / CLOCKS_PER_SEC;
		long crawled_count = crawled - prev_crawled;
		LONG64 bytes_count = bytes_download - prev_bytes;

		double pps = (time_elapse > 0) ? crawled_count / time_elapse : 0.0;
		double mbps = (time_elapse > 0) ? (bytes_count * 8.0 / 1e6) / time_elapse : 0.0;

		printf("      *** crawling %.1f pps @ %.1f Mbps\n", pps, mbps);

		prev_time = now;
		prev_crawled = crawled;
		prev_bytes = bytes_download;
	}
}

Crawler::Crawler() {
	InitializeCriticalSection(&	cs_queue);
	InitializeCriticalSection(&cs_ip);
	InitializeCriticalSection(&cs_host);
	quit_event = CreateEvent(NULL, TRUE, FALSE, NULL);   // manual-reset, initially not signaled
	if (quit_event == NULL) {
		printf("CreateEvent failed with %d\n", GetLastError());
		exit(1);
	}
	extracted = 0;
	host_pass = 0;
	dns_passed = 0;
	ip_passed = 0;
	robots_passed = 0;
	url_crawled = 0;
	links_found = 0;
	bytes_download = 0;
	active_threads = 0; 
	http_2xx = 0;
	http_3xx = 0;
	http_4xx = 0;
	http_5xx = 0;
	http_other = 0;
}

Crawler::~Crawler() {
	DeleteCriticalSection(&cs_queue);
	DeleteCriticalSection(&cs_ip);
	DeleteCriticalSection(&cs_host);
	CloseHandle(quit_event);
	delete[] file_buf;
}

int main(int argc, char* argv[]) {
	clock_t program_start = clock();
	// usage info and exit if wrong argument count
	if (argc != 3) { 
		printf("Failed to run. Usage: hw1.exe <thread-count> <URL-input.txt>\n");
		return 1;
	}
	// check thread count validity
	char* arg_ptr; 
	long thread_count = strtol(argv[1], &arg_ptr, 10);
	if (*arg_ptr != '\0' || thread_count <= 0) {
		printf("Failed to run. Usage: hw1.exe <thread-count> <URL-input.txt>. Thread count must be positive integer.\n");
		exit(1);
	}
	// Start Winsock
	WSADATA wsaData;
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
		printf("Failed to initialzie Winsock\n");
		exit(1);
	}

	Crawler crawler;
	crawler.ReadURLFile(argv[2]);
	crawler.active_threads = thread_count;

	HANDLE stats_handle = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)Crawler::StatsRun, &crawler, 0, NULL);	// start the stats thread

	HANDLE* handles = new HANDLE[thread_count];	// list of crawl threads
	for (int i = 0; i < thread_count; i++) {
		handles[i] = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)Crawler::Run, &crawler, 0, NULL);
	}

	// wait for all the crawl threads to finish and cleanup
	for (int i = 0; i < thread_count; i++)
	{
		WaitForSingleObject(handles[i], INFINITE);
		CloseHandle(handles[i]);
	}
	delete[] handles;

	SetEvent(crawler.quit_event);
	WaitForSingleObject(stats_handle, INFINITE);
	CloseHandle(stats_handle);

	// final summary
	double total_elapsed = (double)(clock() - program_start) / CLOCKS_PER_SEC;
	if (total_elapsed <= 0) total_elapsed = 0.001;   // guard divide-by-zero on a near-instant run

	printf("\nExtracted %ld URLs @ %.0f/s\n", crawler.extracted, crawler.extracted / total_elapsed);
	printf("Looked up %ld DNS names @ %.0f/s\n", crawler.dns_passed, crawler.dns_passed / total_elapsed);
	printf("Attempted %ld site robots @ %.0f/s\n", crawler.robots_passed, crawler.robots_passed / total_elapsed);
	printf("Crawled %ld pages @ %.0f/s (%.2f MB)\n", crawler.url_crawled, crawler.url_crawled / total_elapsed, crawler.bytes_download / (1024.0 * 1024.0));
	printf("Parsed %ld links @ %.0f/s\n", crawler.links_found, crawler.links_found / total_elapsed);
	printf("HTTP codes: 2xx = %ld, 3xx = %ld, 4xx = %ld, 5xx = %ld, other = %ld\n",
		crawler.http_2xx, crawler.http_3xx, crawler.http_4xx, crawler.http_5xx, crawler.http_other);

	WSACleanup();
	return 0;
}

