#include "pch.h"

int main(int argc, char* argv[])
{
	if (argc != 2)
	{
		printf("Usage: hw1.exe <URL>\n");
		return -1;
	}

	char url[MAX_URL_LEN], url_cpy[MAX_URL_LEN];
	if (strlen(argv[1]) >= MAX_URL_LEN) {
		printf("Failed with invalid URL length\n");
		return -1;
	}
	strcpy(url, argv[1]);
	strcpy(url_cpy, url);
	char host[MAX_HOST_LEN];
	int port;
	char request[MAX_REQUEST_LEN];
	int host_bytes; // Number of bytes in the host part of the URL
	char* url_ptr = url_cpy + 7; // Skip the "http://" part

	// Handling the fragment part of the URL
	char* fragment_ptr = strchr(url_ptr, '#');
	if (fragment_ptr != NULL) {
		*fragment_ptr = '\0';
	}

	printf("URL: %s\n", url_cpy); //Print the trimmed URL without the fragment
	printf("\tParsing URL... ");

	// Validating the scheme of the URL
	if (strncmp(url_cpy, "http://", 7) != 0) {
		printf("failed with invalid scheme\n");
		return -1;
	}

	// Handling the request part of the URL
	int request_offset = strcspn(url_ptr, "/?");
	host_bytes = request_offset;
	if (request_offset == strlen(url_ptr)) {
		strcpy(request, "/");
	}
	else {
		if (url_ptr[request_offset] == '?') {
			sprintf(request, "/%s", url_ptr + request_offset);	// Include the '/' top of the request if not present
		}
		else {
			strcpy(request, url_ptr + request_offset);
		}
	}

	// Handling the port part of the URL
	char* colon_ptr = (char*) memchr(url_ptr, ':', request_offset);
	if (colon_ptr == NULL) {
		port = 80;
	}
	else {
		host_bytes = colon_ptr - url_ptr; // Update host_bytes if a port is specified
		char* end_ptr; // Pointer to the end of the result of strtol
		char* port_end = url_ptr + request_offset; // Pointer to the end of the port number in the URL
		port = strtol(colon_ptr + 1, &end_ptr, 10);
		if (port <= 0 || port > 65535 || port_end != end_ptr) {
			printf("failed with invalid port\n");
			return -1;
		}
	}
	if (host_bytes <= 0 || host_bytes >= MAX_HOST_LEN) {
		printf("failed with invalid host length\n");
		return -1;
	}

	// Handling the host part of the URL
	strncpy(host, url_ptr, host_bytes);
	host[host_bytes] = '\0'; // Null-terminate the host string
	printf("host %s, port %d, request %s\n", host, port, request);
}

