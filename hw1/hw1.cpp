/* Peter Vo
 * CSCE 612
 * Fall 2026
 */
#include "pch.h"

int main(int argc, char* argv[]) {

	if (argc != 2) { // usage info if wrong arguments
		printf("Usage: hw1.exe <URL>\n");
		return 1;
	}

	char url_cpy[MAX_URL_LEN];
	if (strlen(argv[1]) >= MAX_URL_LEN) {
		return 1;
	}
	strcpy(url_cpy, argv[1]);
	char host[MAX_HOST_LEN];
	int port;
	char request[MAX_REQUEST_LEN];
	int host_bytes;
	char* url_ptr = url_cpy + 7;

	// Fragment removal
	char* fragment_ptr = strchr(url_ptr, '#');
	if (fragment_ptr != NULL) {
		*fragment_ptr = '\0';
	}

	printf("URL: %s\n", url_cpy);
	printf("\tParsing URL... ");

	// check for valid http scheme
	if (strncmp(url_cpy, "http://", 7) != 0) {
		printf("failed with invalid scheme\n");
		return 1;
	}

	int request_offset = strcspn(url_ptr, "/?");
	if ((int)strlen(url_ptr + request_offset) + 1 >= MAX_REQUEST_LEN) {
		return 1;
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
			return 1;
		}
	}
	if (host_bytes <= 0 || host_bytes >= MAX_HOST_LEN) {
		printf("failed with invalid host length\n");
		return 1;
	}

	// extract host
	strncpy(host, url_ptr, host_bytes);
	host[host_bytes] = '\0';
	printf("host %s, port %d, request %s\n", host, port, request);


	// DNS lookup 
	WSADATA wsaData;
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
		printf("Failed to initialzie Winsock\n");
		return 1;
	}

	clock_t dns_start = clock();

	struct sockaddr_in server;
	server.sin_family = AF_INET;

	printf("\tDoing DNS... ");
	DWORD ip = inet_addr(host);
	if (ip != INADDR_NONE) {
		server.sin_addr.s_addr = ip;
	}
	else {
		struct hostent* lookup_ret = gethostbyname(host);
		if (lookup_ret == NULL) {
			printf("failed with %d\n", WSAGetLastError());
			return 1;
		}
		memcpy(&server.sin_addr, lookup_ret->h_addr, lookup_ret->h_length);
	}

	clock_t dns_end = clock();

	server.sin_port = htons(port);
	char ip_str[IP_STR_LEN];
	strcpy(ip_str, inet_ntoa(server.sin_addr));
	printf("done in %d ms, found %s\n", dns_end - dns_start, ip_str);

	// Establishing the conenction to server 
	SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET) {
		return 1;
	}
	printf("\t* Connecting on page... ");
	clock_t connect_start = clock();
	int connect_ret = connect(sock, (struct sockaddr*)&server, sizeof(server));
	if (connect_ret == SOCKET_ERROR) {
		printf("failed with %d\n", WSAGetLastError());
		closesocket(sock);
		return 1;
	}
	clock_t connect_end = clock();
	printf("done in %d ms\n", connect_end - connect_start);

	// sending GET request
	char get_request[MAX_REQUEST_LEN + MAX_HOST_LEN + 100];
	sprintf(get_request,
		"GET %s HTTP/1.0\r\n"
		"Host: %s\r\n"
		"User-agent: petervocrawler/1.1"
		"\r\nConnection: close\r\n\r\n", request, host);
	send(sock, get_request, (int)strlen(get_request), 0);

	// Recevei loop
	char* buf = (char*)malloc(size_t(INITIAL_BUF_SIZE));
	int allocated_size = INITIAL_BUF_SIZE;
	int cur_pos = 0;
	bool success = 0;
	printf("\tLoading... ");

	clock_t recv_start = clock();
	while (success == 0) {
		// Declaring an empty fd_set/reinserting sock into fd_set
		fd_set fd;
		FD_ZERO(&fd);
		FD_SET(sock, &fd);

		// Setting timeout to 10 seconds
		struct timeval timeout;
		timeout.tv_sec = 10;
		timeout.tv_usec = 0;
		int select_ret = select(0, &fd, NULL, NULL, &timeout);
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
				if (allocated_size - cur_pos < THRESHOLD) {
					int new_size = allocated_size * 2;
					buf = (char*)realloc(buf, new_size);
					allocated_size = new_size;
				}
			}
		}
		else if (select_ret == 0) {
			printf("failed with timeout\n");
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
		return 1;
	}

	if (strncmp(buf, "HTTP/", 5) != 0) {
		printf("failed with non-HTTP header (does not begin with HTTP/)\n");
		return 1;
	}
	printf("done in %d ms with %d bytes\n", recv_end - recv_start, cur_pos);

	// verfiy header, status code
	printf("\tVerifying header... ");
	int status_code;
	sscanf(buf, "HTTP/%*s %d", &status_code);
	printf("status code %d\n", status_code);
	char* body = strstr(buf, "\r\n\r\n");
	int header_len = (int)(body - buf);
	body += 4;
	int body_len = cur_pos - (int) (body - buf);

	// parse html body if status code is 2xx
	if (status_code >= 200 && status_code < 300) {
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
	// print header
	printf("----------------------------------------\n");
	printf("%.*s", header_len, buf);
	closesocket(sock);
	return 0;
}

