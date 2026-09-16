#include "mvg_data.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <zephyr/kernel.h>
#include <zephyr/net/http/client.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/posix/time.h>

#define MVG_HOST        "www.mvg.de"
#define MVG_PORT        "443"
#define MVG_PATH        "/api/bgw-pt/v3/departures?globalId=de%3A09162%3A40&limit=8&offsetInMinutes=0"
#define MVG_CA_TAG      42
#define HTTP_TIMEOUT_MS 15000
#define HTTP_BODY_SIZE  8192
#define HTTP_RECV_SIZE  1024

/* T-TeleSec GlobalRoot Class 3, the trust anchor for www.mvg.de. */
static const unsigned char mvg_ca_certificate[] =
	"-----BEGIN CERTIFICATE-----\n"
	"MIIDwzCCAqugAwIBAgIBATANBgkqhkiG9w0BAQsFADCBgjELMAkGA1UEBhMCREUx\n"
	"KzApBgNVBAoMIlQtU3lzdGVtcyBFbnRlcnByaXNlIFNlcnZpY2VzIEdtYkgxHzAd\n"
	"BgNVBAsMFlQtU3lzdGVtcyBUcnVzdCBDZW50ZXIxJTAjBgNVBAMMHFQtVGVsZVNl\n"
	"YyBHbG9iYWxSb290IENsYXNzIDMwHhcNMDgxMDAxMTAyOTU2WhcNMzMxMDAxMjM1\n"
	"OTU5WjCBgjELMAkGA1UEBhMCREUxKzApBgNVBAoMIlQtU3lzdGVtcyBFbnRlcnBy\n"
	"aXNlIFNlcnZpY2VzIEdtYkgxHzAdBgNVBAsMFlQtU3lzdGVtcyBUcnVzdCBDZW50\n"
	"ZXIxJTAjBgNVBAMMHFQtVGVsZVNlYyBHbG9iYWxSb290IENsYXNzIDMwggEiMA0G\n"
	"CSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQC9dZPwYiJvJK7genasfb3ZJNW4t/zN\n"
	"8ELg63iIVl6bmlQdTQyK9tPPcPRStdiTBONGhnFBSivwKixVA9ZIw+A5OO3yXDw/\n"
	"RLyTPWGrTs0NvvAgJ1gORH8EGoel15YUNpDQSXuhdfsaa3Ox+M6pCSzyU9XDFES4\n"
	"hqX2iys52qMzVNn6chr3IhUciJFrf2blw2qAsCTz34ZFiP0Zf3WHHx+xGwpzJFu5\n"
	"ZeAsVMhg02YXP+HMVDNzkQI6pn97djmiH5a2OK61yJN0HZ65tOVgnS9W0eDrXltM\n"
	"EnAMbEQgqxHY9Bn20pxSN+f6tsIxO0rUFJmtxxr1XV/6B7h8DR/Wgx6zAgMBAAGj\n"
	"QjBAMA8GA1UdEwEB/wQFMAMBAf8wDgYDVR0PAQH/BAQDAgEGMB0GA1UdDgQWBBS1\n"
	"A/d2O2GCahKqGFPrAyGUv/7OyjANBgkqhkiG9w0BAQsFAAOCAQEAVj3vlNW92nOy\n"
	"WL6ukK2YJ5f+AbGwUgC4TeQbIXQbfsDuXmkqJa9c1h3a0nnJ85cp4IaH3gRZD/FZ\n"
	"1GSFS5mvJQQeyUapl96Cshtwn5z2r3Ex3XsFpSzTucpH9sry9uetuUg/vBa3wW30\n"
	"6gmv7PO15wWeph6KU1HWk4HMdJP2udqmJQV0eVp+QD6CSyYRMG7hP0HHRwA11fXT\n"
	"91Q+gT3aSWqas+8QPebrb9HIIkfLzM8BMZLZGOMivgkeGj5asuRrDFR6fUNOuIml\n"
	"e9eiPZaGzPImNC1qkp2aGtAw4l1OBLBfiyB+d8E9lYLRRpo7PHi4b6HQDWSieB4p\n"
	"TpPDpFQUWw==\n"
	"-----END CERTIFICATE-----\n";

static struct net_mgmt_event_callback wifi_callback;
static struct net_mgmt_event_callback ipv4_callback;
static K_SEM_DEFINE(wifi_sem, 0, 1);
static K_SEM_DEFINE(ipv4_sem, 0, 1);
static int wifi_result;
static int64_t synchronized_epoch;
static int64_t synchronized_uptime;

static uint8_t http_receive_buffer[HTTP_RECV_SIZE];
static char http_body[HTTP_BODY_SIZE];
static size_t http_body_length;
static int http_status;
static bool http_overflow;

static void wifi_event_handler(struct net_mgmt_event_callback *callback, uint32_t event,
			       struct net_if *iface)
{
	ARG_UNUSED(iface);

	if (event == NET_EVENT_WIFI_CONNECT_RESULT) {
		const struct wifi_status *status = callback->info;

		wifi_result = status == NULL ? -EIO : -status->status;
		k_sem_give(&wifi_sem);
	}
}

static void ipv4_event_handler(struct net_mgmt_event_callback *callback, uint32_t event,
			       struct net_if *iface)
{
	ARG_UNUSED(callback);
	ARG_UNUSED(iface);

	if (event == NET_EVENT_IPV4_ADDR_ADD) {
		k_sem_give(&ipv4_sem);
	}
}

static int synchronize_time(void)
{
	struct sntp_time sntp_time;
	struct timespec system_time;
	int error;

	error = sntp_simple("pool.ntp.org", 10000, &sntp_time);
	if (error < 0) {
		printk("SNTP failed: %d\n", error);
		return error;
	}

	synchronized_epoch = (int64_t)sntp_time.seconds;
	synchronized_uptime = k_uptime_get() / 1000;
	system_time.tv_sec = (time_t)sntp_time.seconds;
	system_time.tv_nsec = 0;
	if (clock_settime(CLOCK_REALTIME, &system_time) < 0) {
		error = -errno;
		printk("Could not set realtime clock: %d\n", error);
		return error;
	}
	return 0;
}

static int64_t current_epoch(void)
{
	if (synchronized_epoch == 0) {
		return 0;
	}
	return synchronized_epoch + (k_uptime_get() / 1000) - synchronized_uptime;
}

static void http_response_callback(struct http_response *response, enum http_final_call final_data,
				   void *user_data)
{
	ARG_UNUSED(user_data);
	ARG_UNUSED(final_data);

	http_status = response->http_status_code;
	if (response->body_frag_start == NULL || response->body_frag_len == 0) {
		return;
	}
	if (response->body_frag_len > sizeof(http_body) - 1 - http_body_length) {
		http_overflow = true;
		return;
	}
	memcpy(http_body + http_body_length, response->body_frag_start, response->body_frag_len);
	http_body_length += response->body_frag_len;
	http_body[http_body_length] = '\0';
}

static int configure_tls_socket(int socket)
{
	sec_tag_t tags[] = {MVG_CA_TAG};
	int verify = TLS_PEER_VERIFY_REQUIRED;
	int error;

	error = zsock_setsockopt(socket, SOL_TLS, TLS_SEC_TAG_LIST, tags, sizeof(tags));
	if (error < 0) {
		return -errno;
	}
	error = zsock_setsockopt(socket, SOL_TLS, TLS_PEER_VERIFY, &verify, sizeof(verify));
	if (error < 0) {
		return -errno;
	}
	error = zsock_setsockopt(socket, SOL_TLS, TLS_HOSTNAME, MVG_HOST, sizeof(MVG_HOST));
	return error < 0 ? -errno : 0;
}

static int fetch_departures(void)
{
	static const char *headers[] = {
		"User-Agent: Zephyr-MVG-Epaper/1.0\r\n",
		"Connection: close\r\n",
		NULL,
	};
	struct zsock_addrinfo hints = {
		.ai_family = AF_INET,
		.ai_socktype = SOCK_STREAM,
	};
	struct zsock_addrinfo *addresses = NULL;
	struct http_request request;
	int socket = -1;
	int error;

	error = zsock_getaddrinfo(MVG_HOST, MVG_PORT, &hints, &addresses);
	if (error != 0) {
		return -EHOSTUNREACH;
	}

	socket = zsock_socket(addresses->ai_family, addresses->ai_socktype, IPPROTO_TLS_1_2);
	if (socket < 0) {
		error = -errno;
		goto out;
	}
	error = configure_tls_socket(socket);
	if (error < 0) {
		goto out;
	}
	error = zsock_connect(socket, addresses->ai_addr, addresses->ai_addrlen);
	if (error < 0) {
		error = -errno;
		goto out;
	}

	http_body_length = 0;
	http_status = 0;
	http_overflow = false;
	http_body[0] = '\0';
	memset(&request, 0, sizeof(request));
	request.method = HTTP_GET;
	request.url = MVG_PATH;
	request.host = MVG_HOST;
	request.protocol = "HTTP/1.1";
	request.header_fields = headers;
	request.response = http_response_callback;
	request.recv_buf = http_receive_buffer;
	request.recv_buf_len = sizeof(http_receive_buffer);

	error = http_client_req(socket, &request, HTTP_TIMEOUT_MS, NULL);
	if (error >= 0 && http_status != 200) {
		error = -EBADMSG;
	}
	if (error >= 0 && (http_overflow || http_body_length == 0)) {
		error = http_overflow ? -ENOBUFS : -ENODATA;
	}

out:
	if (socket >= 0) {
		zsock_close(socket);
	}
	zsock_freeaddrinfo(addresses);
	return error < 0 ? error : 0;
}

static const char *find_field(const char *start, const char *end, const char *name)
{
	char pattern[48];
	const char *field;
	size_t pattern_length;

	snprintk(pattern, sizeof(pattern), "\"%s\"", name);
	pattern_length = strlen(pattern);
	field = start;
	while (field < end) {
		field = strstr(field, pattern);
		if (field == NULL || field + pattern_length >= end) {
			return NULL;
		}
		field += pattern_length;
		while (field < end && isspace((unsigned char)*field)) {
			field++;
		}
		if (field < end && *field == ':') {
			field++;
			while (field < end && isspace((unsigned char)*field)) {
				field++;
			}
			return field;
		}
	}
	return NULL;
}

static void append_character(char *output, size_t output_size, size_t *length, char character)
{
	if (*length + 1 < output_size) {
		output[(*length)++] = character;
	}
}

static void append_codepoint(char *output, size_t output_size, size_t *length, unsigned int value)
{
	switch (value) {
	case 0x00c4:
	case 0x00e4:
		append_character(output, output_size, length, 'a');
		append_character(output, output_size, length, 'e');
		break;
	case 0x00d6:
	case 0x00f6:
		append_character(output, output_size, length, 'o');
		append_character(output, output_size, length, 'e');
		break;
	case 0x00dc:
	case 0x00fc:
		append_character(output, output_size, length, 'u');
		append_character(output, output_size, length, 'e');
		break;
	case 0x00df:
		append_character(output, output_size, length, 's');
		append_character(output, output_size, length, 's');
		break;
	default:
		append_character(output, output_size, length, value < 0x80 ? (char)value : '?');
		break;
	}
}

static int hex_value(char value)
{
	if (value >= '0' && value <= '9') {
		return value - '0';
	}
	value = (char)tolower((unsigned char)value);
	return value >= 'a' && value <= 'f' ? value - 'a' + 10 : -1;
}

static bool extract_string(const char *start, const char *end, const char *name, char *output,
			   size_t output_size)
{
	const unsigned char *input = (const unsigned char *)find_field(start, end, name);
	size_t length = 0;

	if (input == NULL || input >= (const unsigned char *)end || *input++ != '"') {
		return false;
	}
	while (input < (const unsigned char *)end && *input != '"') {
		if (*input == '\\' && input + 1 < (const unsigned char *)end) {
			input++;
			if (*input == 'u' && input + 4 < (const unsigned char *)end) {
				unsigned int codepoint = 0;
				bool valid = true;

				for (int index = 1; index <= 4; ++index) {
					int digit = hex_value((char)input[index]);
					if (digit < 0) {
						valid = false;
						break;
					}
					codepoint = codepoint * 16U + (unsigned int)digit;
				}
				append_codepoint(output, output_size, &length,
						 valid ? codepoint : '?');
				input += 5;
				continue;
			}
			append_character(output, output_size, &length,
					 *input == 'n' || *input == 'r' || *input == 't'
						 ? ' '
						 : (char)*input);
			input++;
			continue;
		}
		if (*input < 0x80) {
			append_character(output, output_size, &length, (char)*input++);
		} else if (*input == 0xc3 && input + 1 < (const unsigned char *)end) {
			append_codepoint(output, output_size, &length, 0x00c0U + input[1] - 0x80U);
			input += 2;
		} else {
			append_character(output, output_size, &length, '?');
			input +=
				(*input & 0xf0U) == 0xe0U ? 3 : ((*input & 0xf8U) == 0xf0U ? 4 : 2);
		}
	}
	output[length] = '\0';
	return true;
}

static bool extract_int64(const char *start, const char *end, const char *name, int64_t *value)
{
	const char *input = find_field(start, end, name);
	char *after;
	long long parsed;

	if (input == NULL || input >= end || (!isdigit((unsigned char)*input) && *input != '-')) {
		return false;
	}
	parsed = strtoll(input, &after, 10);
	if (after == input || after > end) {
		return false;
	}
	*value = parsed;
	return true;
}

static bool extract_bool(const char *start, const char *end, const char *name)
{
	const char *input = find_field(start, end, name);

	return input != NULL && input + 4 <= end && strncmp(input, "true", 4) == 0;
}

static int weekday(int year, int month, int day)
{
	static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};

	if (month < 3) {
		year--;
	}
	return (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + day) % 7;
}

static int last_sunday(int year, int month)
{
	return 31 - weekday(year, month, 31);
}

static int munich_utc_offset(const struct tm *utc)
{
	int month = utc->tm_mon + 1;
	int day = utc->tm_mday;
	int year = utc->tm_year + 1900;

	if (month > 3 && month < 10) {
		return 2;
	}
	if (month < 3 || month > 10) {
		return 1;
	}
	if (month == 3) {
		int transition = last_sunday(year, month);
		return day > transition || (day == transition && utc->tm_hour >= 1) ? 2 : 1;
	}
	int transition = last_sunday(year, month);
	return day < transition || (day == transition && utc->tm_hour < 1) ? 2 : 1;
}

static void format_munich_time(char *output, size_t output_size, int64_t epoch)
{
	time_t timestamp = (time_t)epoch;
	struct tm utc;
	int hour;

	gmtime_r(&timestamp, &utc);
	hour = (utc.tm_hour + munich_utc_offset(&utc)) % 24;
	snprintk(output, output_size, "%02d:%02d", hour, utc.tm_min);
}

static const char *find_object_end(const char *start, const char *end)
{
	int depth = 0;
	bool in_string = false;
	bool escaped = false;

	for (const char *cursor = start; cursor < end; ++cursor) {
		if (in_string) {
			if (escaped) {
				escaped = false;
			} else if (*cursor == '\\') {
				escaped = true;
			} else if (*cursor == '"') {
				in_string = false;
			}
			continue;
		}
		if (*cursor == '"') {
			in_string = true;
		} else if (*cursor == '{') {
			depth++;
		} else if (*cursor == '}' && --depth == 0) {
			return cursor + 1;
		}
	}
	return NULL;
}

static int parse_departures(struct mvg_data *data)
{
	struct mvg_data parsed = {0};
	const char *cursor = http_body;
	const char *end = http_body + http_body_length;
	int64_t now = current_epoch();

	while (parsed.count < MVG_MAX_DEPARTURES && cursor < end) {
		const char *object_start = memchr(cursor, '{', (size_t)(end - cursor));
		const char *object_end;
		struct mvg_departure *departure;
		int64_t planned;
		int64_t realtime;
		int64_t delay = 0;
		int64_t selected;

		if (object_start == NULL ||
		    (object_end = find_object_end(object_start, end)) == NULL) {
			break;
		}
		departure = &parsed.departures[parsed.count];
		if (!extract_string(object_start, object_end, "label", departure->line,
				    sizeof(departure->line)) ||
		    !extract_string(object_start, object_end, "destination", departure->destination,
				    sizeof(departure->destination)) ||
		    !extract_int64(object_start, object_end, "plannedDepartureTime", &planned)) {
			cursor = object_end;
			continue;
		}

		selected =
			extract_int64(object_start, object_end, "realtimeDepartureTime", &realtime)
				? realtime
				: planned;
		extract_int64(object_start, object_end, "delayInMinutes", &delay);
		selected /= 1000;
		format_munich_time(departure->departure_time, sizeof(departure->departure_time),
				   selected);
		departure->minutes = selected <= now ? 0 : (int)((selected - now + 59) / 60);
		departure->delay_minutes = (int)delay;
		departure->realtime = extract_bool(object_start, object_end, "realtime");
		departure->cancelled = extract_bool(object_start, object_end, "cancelled");
		parsed.count++;
		cursor = object_end;
	}

	if (parsed.count == 0) {
		return -ENODATA;
	}
	memcpy(data->departures, parsed.departures, sizeof(data->departures));
	data->count = parsed.count;
	data->live = true;
	format_munich_time(data->updated, sizeof(data->updated), now);
	snprintk(data->status, sizeof(data->status), "Realtime departures");
	return 0;
}

static void add_demo_departure(struct mvg_data *data, const char *line, const char *destination,
			       const char *departure_time, int minutes, int delay, bool realtime,
			       bool cancelled)
{
	struct mvg_departure *departure = &data->departures[data->count++];

	snprintk(departure->line, sizeof(departure->line), "%s", line);
	snprintk(departure->destination, sizeof(departure->destination), "%s", destination);
	snprintk(departure->departure_time, sizeof(departure->departure_time), "%s",
		 departure_time);
	departure->minutes = minutes;
	departure->delay_minutes = delay;
	departure->realtime = realtime;
	departure->cancelled = cancelled;
}

void mvg_data_load_demo(struct mvg_data *data)
{
	memset(data, 0, sizeof(*data));
	add_demo_departure(data, "U3", "Moosach", "08:43", 2, 0, true, false);
	add_demo_departure(data, "U6", "Garching-Forschungszentrum", "08:45", 4, 1, true, false);
	add_demo_departure(data, "58", "CityRing Hauptbahnhof", "08:47", 6, 0, true, false);
	add_demo_departure(data, "U3", "Fuerstenried West", "08:49", 8, 0, true, false);
	add_demo_departure(data, "U6", "Klinikum Grosshadern", "08:51", 10, 2, true, false);
	add_demo_departure(data, "68", "CityRing via Ostbahnhof", "08:53", 12, 0, false, false);
	snprintk(data->updated, sizeof(data->updated), "sample");
	snprintk(data->status, sizeof(data->status), "Add secrets.conf for live data");
}

int mvg_data_connect(void)
{
	struct wifi_connect_req_params parameters = {0};
	struct net_if *interface = net_if_get_default();
	int error;

	if (CONFIG_MVG_WIFI_SSID[0] == '\0') {
		return -ENOENT;
	}

	net_mgmt_init_event_callback(&wifi_callback, wifi_event_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT);
	net_mgmt_init_event_callback(&ipv4_callback, ipv4_event_handler, NET_EVENT_IPV4_ADDR_ADD);
	net_mgmt_add_event_callback(&wifi_callback);
	net_mgmt_add_event_callback(&ipv4_callback);

	parameters.ssid = (const uint8_t *)CONFIG_MVG_WIFI_SSID;
	parameters.ssid_length = strlen(CONFIG_MVG_WIFI_SSID);
	parameters.psk = (const uint8_t *)CONFIG_MVG_WIFI_PASSWORD;
	parameters.psk_length = strlen(CONFIG_MVG_WIFI_PASSWORD);
	parameters.security =
		parameters.psk_length == 0 ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK;
	parameters.band = WIFI_FREQ_BAND_UNKNOWN;
	parameters.channel = WIFI_CHANNEL_ANY;
	parameters.mfp = WIFI_MFP_OPTIONAL;

	wifi_result = -EINPROGRESS;
	error = net_mgmt(NET_REQUEST_WIFI_CONNECT, interface, &parameters, sizeof(parameters));
	if (error < 0) {
		return error;
	}
	error = k_sem_take(&wifi_sem, K_SECONDS(20));
	if (error < 0) {
		return -ETIMEDOUT;
	}
	if (wifi_result < 0) {
		return wifi_result;
	}
	net_dhcpv4_start(interface);
	error = k_sem_take(&ipv4_sem, K_SECONDS(20));
	if (error < 0) {
		return -ETIMEDOUT;
	}

	error = synchronize_time();
	if (error < 0) {
		return error;
	}
	error = tls_credential_add(MVG_CA_TAG, TLS_CREDENTIAL_CA_CERTIFICATE, mvg_ca_certificate,
				   sizeof(mvg_ca_certificate));
	return error == -EEXIST ? 0 : error;
}

int mvg_data_refresh(struct mvg_data *data)
{
	int error = fetch_departures();

	if (error == 0) {
		error = parse_departures(data);
	}
	if (error < 0) {
		data->live = false;
		snprintk(data->status, sizeof(data->status), "MVG unavailable (%d)", error);
	}
	return error;
}
