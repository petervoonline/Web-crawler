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
	printf("\tLoading... ");
	clock_t recv_start = clock();
	int max_down_time = 10; // download time can't exceed a total of 10s
	while (success == 0) {
		// Declaring an empty fd_set/reinserting sock into fd_set
		fd_set fd;
		FD_ZERO(&fd);
		FD_SET(sock, &fd);
		int timeout_val = max_down_time - (clock() - recv_start)/1000; //avoid substract , checkf if clock is belowe end time, clock is current so set a temp, always possitive
		// Setting timeout to remaining time for download
		struct timeval timeout;
		timeout.tv_sec = timeout_val;
		timeout.tv_usec = 0;
		int select_ret;
		if (timeout_val <= 0) {
			select_ret = 0; // slow download
		}
		else {
			select_ret = select(0, &fd, NULL, NULL, &timeout);
		}

		if (select_ret > 0) {
			int bytes = recv(sock, buf + cur_pos, allocated_size - cur_pos, 0);
			if (bytes == SOCKET_ERROR) {
				printf("failed with %d on recv\n", WSAGetLastError());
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
					printf("failed with exceeding max\n");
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
		else if (select_ret == 0) {
			printf("failed with slow download\n");
			break;
		}
		else {
			printf("failed with %d\n", WSAGetLastError());
			break;
		}
	}
	clock_t recv_end = clock();

	// recv loop is broken by timeout or error
	if (!success) {
		return false;
	}

	if (strncmp(buf, "HTTP/", 5) != 0) {
		printf("failed with non-HTTP header (does not begin with HTTP/)\n");
		return false;
	}
	printf("done in %d ms with %d bytes\n", recv_end - recv_start, cur_pos);
	return true;
}

bool Download(Socket& r_sock, struct sockaddr_in& server, const char* host,
	const char* path, const char* method, int code_base, int max_size, bool is_page) {
	// Establishing the connection to server
	SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET) {
		printf("Failed to establish socket with %d\n", WSAGetLastError());
		return false;
	}
	
	if (is_page) {
		printf("\t* Connecting on page... ");
	}
	else {
		printf("\tConnecting on robots... ");
	}
	clock_t connect_start = clock();
	int connect_ret = connect(sock, (struct sockaddr*)&server, sizeof(server));
	if (connect_ret == SOCKET_ERROR) {
		printf("failed with %d\n", WSAGetLastError());
		closesocket(sock);
		return false;
	}
	clock_t connect_end = clock();
	printf("done in %d ms\n", connect_end - connect_start);

	// sending GET/HEAD request
	char send_request_buf[MAX_REQUEST_LEN + MAX_HOST_LEN + 100];
	sprintf(send_request_buf,
		"%s %s HTTP/1.0\r\n"
		"Host: %s\r\n"
		"User-agent: petervocrawler/1.2"
		"\r\nConnection: close\r\n\r\n", method, path, host);
	send(sock, send_request_buf, (int)strlen(send_request_buf), 0);

	// Receive loop
	if (!r_sock.Read(sock, max_size)) {
		closesocket(sock);
		return false;
	}

	// Verfiy header, status code
	printf("\tVerifying header... ");
	int status_code;
	sscanf(r_sock.buf, "HTTP/%*s %d", &status_code);
	printf("status code %d\n", status_code);

	if (status_code >= (code_base + 100) || status_code < code_base) {
		closesocket(sock);
		return false;
	}
	closesocket(sock);
	return true;

}


int main(int argc, char* argv[]) {

	// usage info and exit if wrong argument count, thread count isn't 1, or url input file error
	if (argc != 3) { 
		printf("Usage: hw1.exe 1 <URL-input.txt>\n");
		return 1;
	}
	else if (strcmp(argv[1], "1") != 0) {
		printf("Usage: hw1.exe 1 <URL-input.txt>. Thread count must be 1\n");
		return 1;
	}

	HANDLE h_file = CreateFile(argv[2], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL);
	// process errors
	if (h_file == INVALID_HANDLE_VALUE) {
		printf("CreateFile failed with %d\n", GetLastError());
		return 1;
	}

	// get file size
	LARGE_INTEGER li_size;
	BOOL b_get_size = GetFileSizeEx(h_file, &li_size);
	// process errors
	if (b_get_size == 0)
	{
		printf("GetFileSizeEx error %d\n", GetLastError());
		return 1;
	}

	// read file into a buffer
	int file_size = (DWORD)li_size.QuadPart;			// assumes file size is below 2GB; otherwise, an __int64 is needed
	DWORD bytes_read;
	// allocate buffer
	char* file_buf = new char[file_size + 1];
	// read into the buffer
	BOOL b_read = ReadFile(h_file, file_buf, file_size, &bytes_read, NULL);
	// process errors
	if (b_read == 0 || bytes_read != file_size)
	{
		printf("ReadFile failed with %d\n", GetLastError());
		return 1;
	}

	// done with the file
	CloseHandle(h_file);

	file_buf[file_size] = '\0';
	printf("Opened %s with size %d\n", argv[2], file_size);
	
	char* file_ptr = file_buf;
	int url_offset; //offset at the end of the url before the first seperators
	int separator_offset; //offset after the first seperators 
	char url_cpy[MAX_URL_LEN];
	set<DWORD> seenIPs;
	set<string> seenHosts;
	Socket recv_sock; // reusing the Socket for all connections
	while (true) {
		if (*file_ptr == '\0') {
			break;
		}
		char* url_start = file_ptr;
		url_offset = strcspn(file_ptr, "\r\n"); 
		file_ptr = file_ptr + url_offset;
		separator_offset = strspn(file_ptr, "\r\n");
		file_ptr = file_ptr + separator_offset;

		if (url_offset >= MAX_URL_LEN) {
			printf("Failed invalid URL Length\n");
			continue;
		}
		memcpy(url_cpy, url_start, url_offset);
		url_cpy[url_offset] = '\0';

		char host[MAX_HOST_LEN];
		int port;
		char request[MAX_REQUEST_LEN];
		int host_bytes;

		// Fragment removal
		char* fragment_ptr = strchr(url_cpy, '#');
		if (fragment_ptr != NULL) {
			*fragment_ptr = '\0';
		}

		printf("URL: %s\n", url_cpy);
		printf("\tParsing URL... ");

		// check for valid http scheme
		if (strncmp(url_cpy, "http://", 7) != 0) {
			printf("failed with invalid scheme\n");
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
				printf("failed with invalid port\n");
				continue;
			}
		}
		if (host_bytes <= 0 || host_bytes >= MAX_HOST_LEN) {
			printf("failed with invalid host length\n");
			continue;
		}

		// extract host
		strncpy(host, url_ptr, host_bytes);
		host[host_bytes] = '\0';
		printf("host %s, port %d\n", host, port);

		// Uniqueness check on hostname
		auto host_result = seenHosts.insert(host);
		if (host_result.second == true) {
			printf("\tChecking host uniqueness... passed\n");
		}
		else {
			printf("\tChecking host uniqueness... failed\n");
			continue;
		}

		// DNS lookup 
		WSADATA wsaData;
		if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
			printf("Failed to initialzie Winsock\n");
			continue;
		}
		clock_t dns_start = clock();
		struct sockaddr_in server;
		server.sin_family = AF_INET;

		printf("\tDoing DNS... ");
		DWORD ip = inet_addr(host);
		if (ip != INADDR_NONE) { // If host is already numerical IP
			server.sin_addr.s_addr = ip;
		}
		else { // If not, does DNS query
			struct hostent* lookup_ret = gethostbyname(host);
			if (lookup_ret == NULL) {
				printf("failed with %d\n", WSAGetLastError());
				continue;
			}
			memcpy(&server.sin_addr, lookup_ret->h_addr, lookup_ret->h_length);
		}
		clock_t dns_end = clock();
		server.sin_port = htons(port);
		char ip_str[IP_STR_LEN];
		strcpy(ip_str, inet_ntoa(server.sin_addr));
		printf("done in %d ms, found %s\n", dns_end - dns_start, ip_str);
		
		// Uniqueness check on IP
		auto ip_result = seenIPs.insert(server.sin_addr.s_addr);
		if (ip_result.second == true) {
			printf("\tChecking IP uniqueness... passed\n");
		}
		else {
			printf("\tChecking IP uniqueness... failed\n");
			continue;
		}

		// Connecting on robots
		if (!Download(recv_sock, server, host, "/robots.txt", "HEAD", 400, MAX_ROBOTS_SIZE, false)) {
			continue;
		}
		// Connecting on the pages
		// parse html body if status code is 2xx
		if (Download(recv_sock, server, host, request, "GET", 200, MAX_PAGE_SIZE, true)) {
			char* body = strstr(recv_sock.buf, "\r\n\r\n");
			if (body == NULL) {
				printf("Failed with invalid header body\n");
				continue;
			}
			body += 4;
			int body_len = recv_sock.cur_pos - (int)(body - recv_sock.buf);
			clock_t parse_start = clock();
			HTMLParserBase* parser = new HTMLParserBase;
			int links;
			parser->Parse(body, body_len, url_cpy, (int)strlen(url_cpy), &links);
			clock_t parse_end = clock();
			if (links < 0) {
				links = 0;
			}
			printf("\t+ Parsing page... done in %d ms with %d links\n", parse_end - parse_start, links);
			delete parser;
		}
	}
	free(recv_sock.buf);  
	delete[] file_buf; // free memory for file_buf 
	return 0;
}

