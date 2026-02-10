/*
 * A partial implementation of HTTP/1.0
 *
 * This code is mainly intended as a replacement for the book's 'tiny.c' server
 * It provides a *partial* implementation of HTTP/1.0 which can form a basis for
 * the assignment.
 *
 * @author G. Back for CS 3214 Spring 2018
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdbool.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
#include <fcntl.h>
#include <assert.h>
#include <linux/limits.h>

#include "http.h"
#include "hexdump.h"
#include "socket.h"
#include "bufio.h"
#include "main.h"
#include <jansson.h>
#include <dirent.h>

static struct {
    char *user_name;
    char *user_pass;
    char *secret;
    size_t secret_len;
    bool initialized;
} auth_config = {0};

void http_init_auth_config(void)
{
    auth_config.user_name = getenv("USER_NAME");
    auth_config.user_pass = getenv("USER_PASS");
    auth_config.secret = getenv("SECRET");
    
    if (auth_config.secret) {
        auth_config.secret_len = strlen(auth_config.secret);
    }
    
    auth_config.initialized = true;
}

static char EMPTY_JSON[] = "{}";
static const size_t EMPTY_JSON_LEN = 2;

// Need macros here because of the sizeof
#define CRLF "\r\n"
#define CR "\r"
#define STARTS_WITH(field_name, header) \
    (!strncasecmp(field_name, header, sizeof(header) - 1))

/* Parse HTTP request line, setting req_method, req_path, and req_version. */
static bool
http_parse_request(struct http_transaction *ta)
{
    size_t req_offset;
    ssize_t len = bufio_readline(ta->client->bufio, &req_offset);
    if (len < 2)       // error, EOF, or less than 2 characters
        return false;

    char *request = bufio_offset2ptr(ta->client->bufio, req_offset);
    request[len-2] = '\0';  // replace LF with 0 to ensure zero-termination
    char *endptr;
    char *method = strtok_r(request, " ", &endptr);
    if (method == NULL)
        return false;

    if (!strcmp(method, "GET"))
        ta->req_method = HTTP_GET;
    else if (!strcmp(method, "POST"))
        ta->req_method = HTTP_POST;
    else
        ta->req_method = HTTP_UNKNOWN;

    char *req_path = strtok_r(NULL, " ", &endptr);
    if (req_path == NULL)
        return false;

    ta->req_path = bufio_ptr2offset(ta->client->bufio, req_path);

    char *http_version = strtok_r(NULL, CR, &endptr);
    if (http_version == NULL)  // would be HTTP 0.9
        return false;

    // record client's HTTP version in request
    if (!strcmp(http_version, "HTTP/1.1"))
        ta->req_version = HTTP_1_1;
    else if (!strcmp(http_version, "HTTP/1.0"))
        ta->req_version = HTTP_1_0;
    else
        return false;

    return true;
}

/* Process HTTP headers. */
static bool
http_process_headers(struct http_transaction *ta)
{
    for (;;) {
        size_t header_offset;
        ssize_t len = bufio_readline(ta->client->bufio, &header_offset);
        if (len <= 0)
            return false;

        char *header = bufio_offset2ptr(ta->client->bufio, header_offset);
        if (len == 2 && STARTS_WITH(header, CRLF))       // empty CRLF
            return true;

        header[len-2] = '\0';
        /* Each header field consists of a name followed by a 
         * colon (":") and the field value. Field names are 
         * case-insensitive. The field value MAY be preceded by 
         * any amount of LWS, though a single SP is preferred.
         */
        char *endptr;
        char *field_name = strtok_r(header, ":", &endptr);
        if (field_name == NULL)
            return false;

        // skip white space
        char *field_value = endptr;
        while (*field_value == ' ' || *field_value == '\t')
            field_value++;

        // you may print the header like so
        // printf("Header: %s: %s\n", field_name, field_value);
        if (!strcasecmp(field_name, "Content-Length")) {
            ta->req_content_len = atoi(field_value);
        }

        /* Handle other headers here. Both field_value and field_name
         * are zero-terminated strings.
         */
        if (!strcasecmp(field_name, "Connection")) {
            if (!strcasecmp(field_value, "close")) {
                ta->close_connection = true;
            } else if (!strcasecmp(field_value, "keep-alive")) {
                ta->close_connection = false;
            }
        }
        
        // Handles bytes 100-200, prob have to expand later
        // Parse range header
        if (!strcasecmp(field_name, "Range")) { // idk if this field name is correct
            // Expect: bytes=start-end
            if (!strncasecmp(field_value, "bytes=", 6)) {
                char *range = field_value + 6;
                char *dash = strchr(range, '-');

                if (dash) {
                    *dash = '\0';
                    ta->range_start = atoll(range);
                    // ta->range_end = atoll(dash + 1);
                    ta->range_end = (*(dash + 1) != '\0') ? atoll(dash + 1) : -1;
                    ta->has_range = true;
                }
            }

        }

        // Process cookie header (jwt)
        // Do not copy token just keep a pointer to bufio memory
        if (!strcasecmp(field_name, "Cookie")) {
            char *cookie = field_value;
            char *saveptr = NULL;

            for (char *tok = strtok_r(cookie, ";", &saveptr);
                 tok != NULL;
                 tok = strtok_r(NULL, ";", &saveptr)) {
                
                // Trim leading spaces
                while (*tok == ' ') tok++;
                
                char *eq = strchr(tok, '=');
                if (!eq) continue;
                
                *eq = '\0';
                char *name = tok;
                char *value = eq + 1;
                
                if (strcmp(name, "auth_jwt") == 0) {
                    char *end = strpbrk(value, "\r\n");
                    if (!end) end = value + strlen(value);
                
                    ta->auth_token_offset =
                        bufio_ptr2offset(ta->client->bufio, value);
                    ta->auth_token_length = end - value;
                
                    break; // stop once we find the correct cookie
                }
            }
        }

        if (ta->req_version == HTTP_1_1) {
            ta->close_connection = false;
        } else {
            ta->close_connection = true;
        }
    }
}

const int MAX_HEADER_LEN = 2048;

/* add a formatted header to the response buffer. */
void 
http_add_header(buffer_t * resp, char* key, char* fmt, ...)
{
    va_list ap;

    buffer_appends(resp, key);
    buffer_appends(resp, ": ");

    va_start(ap, fmt);
    char *error = buffer_ensure_capacity(resp, MAX_HEADER_LEN);
    int len = vsnprintf(error, MAX_HEADER_LEN, fmt, ap);
    resp->len += len > MAX_HEADER_LEN ? MAX_HEADER_LEN - 1 : len;
    va_end(ap);

    buffer_appends(resp, "\r\n");
}

/* add a content-length header. */
static void
add_content_length(buffer_t *res, size_t len)
{
    http_add_header(res, "Content-Length", "%ld", len);
}

/* start the response by writing the first line of the response 
 * to the response buffer.  Used in send_response_header */
static void
start_response(struct http_transaction * ta, buffer_t *res)
{
    buffer_init(res, 80);

    /* Hint: you must change this as you implement HTTP/1.1.
     * Respond with the highest version the client supports
     * as indicated in the version field of the request.
     */
    if(ta->req_version == HTTP_1_1) {
        buffer_appends(res, "HTTP/1.1 ");
    } else {
        buffer_appends(res, "HTTP/1.0 ");
    }

    switch (ta->resp_status) {
    case HTTP_OK:
        buffer_appends(res, "200 OK");
        break;
    case HTTP_PARTIAL_CONTENT:
        buffer_appends(res, "206 Partial Content");
        break;
    case HTTP_BAD_REQUEST:
        buffer_appends(res, "400 Bad Request");
        break;
    case HTTP_PERMISSION_DENIED:
        buffer_appends(res, "403 Permission Denied");
        break;
    case HTTP_NOT_FOUND:
        buffer_appends(res, "404 Not Found");
        break;
    case HTTP_METHOD_NOT_ALLOWED:
        buffer_appends(res, "405 Method Not Allowed");
        break;
    case HTTP_REQUEST_TIMEOUT:
        buffer_appends(res, "408 Request Timeout");
        break;
    case HTTP_REQUEST_TOO_LONG:
        buffer_appends(res, "414 Request Too Long");
        break;
    case HTTP_NOT_IMPLEMENTED:
        buffer_appends(res, "501 Not Implemented");
        break;
    case HTTP_SERVICE_UNAVAILABLE:
        buffer_appends(res, "503 Service Unavailable");
        break;
    case HTTP_INTERNAL_ERROR:
        buffer_appends(res, "500 Internal Server Error");
        break;
    default:  /* else */
        buffer_appends(res, "500 This is not a valid status code."
                "Did you forget to set resp_status?");
        break;
    }
    buffer_appends(res, CRLF);
}

/* Send response headers to client in a single system call. */
static bool
send_response_header(struct http_transaction *ta)
{
    buffer_t response;
    start_response(ta, &response);
    buffer_appends(&ta->resp_headers, CRLF);

    buffer_t *response_and_headers[2] = {
        &response, &ta->resp_headers
    };

    int rc = bufio_sendbuffers(ta->client->bufio, response_and_headers, 2);
    buffer_delete(&response);
    return rc != -1;
}

/* Send a full response to client with the content in resp_body. */
static bool
send_response(struct http_transaction *ta)
{
    // add content-length.  All other headers must have already been set.
    add_content_length(&ta->resp_headers, ta->resp_body.len);
    buffer_appends(&ta->resp_headers, CRLF);

    buffer_t response;
    start_response(ta, &response);

    buffer_t *response_and_headers[3] = {
        &response, &ta->resp_headers, &ta->resp_body
    };

    int rc = bufio_sendbuffers(ta->client->bufio, response_and_headers, 3);
    buffer_delete(&response);
    return rc != -1;
}

const int MAX_ERROR_LEN = 2048;

/* Send an error response. */
static bool
send_error(struct http_transaction * ta, enum http_response_status status, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    char *error = buffer_ensure_capacity(&ta->resp_body, MAX_ERROR_LEN);
    int len = vsnprintf(error, MAX_ERROR_LEN, fmt, ap);
    ta->resp_body.len += len > MAX_ERROR_LEN ? MAX_ERROR_LEN - 1 : len;
    va_end(ap);
    ta->resp_status = status;
    http_add_header(&ta->resp_headers, "Content-Type", "text/plain");
    return send_response(ta);
}

/* Send Not Found response. */
static bool
send_not_found(struct http_transaction *ta)
{
    return send_error(ta, HTTP_NOT_FOUND, "File %s not found", 
        bufio_offset2ptr(ta->client->bufio, ta->req_path));
}

/* A start at assigning an appropriate mime type.  Real-world 
 * servers use more extensive lists such as /etc/mime.types
 */
static const char *
guess_mime_type(char *filename)
{
    char *suffix = strrchr(filename, '.');
    if (suffix == NULL)
        return "text/plain";

    if (!strcasecmp(suffix, ".html"))
        return "text/html";

    if (!strcasecmp(suffix, ".gif"))
        return "image/gif";

    if (!strcasecmp(suffix, ".png"))
        return "image/png";

    if (!strcasecmp(suffix, ".jpg"))
        return "image/jpeg";

    if (!strcasecmp(suffix, ".js"))
        return "text/javascript";

    /* hint: you need to add support for (at least) .css, .svg, and .mp4
     * You can grep /etc/mime.types for the correct types */
     if (!strcasecmp(suffix, ".css"))
        return "text/css";

    if (!strcasecmp(suffix, ".svg"))
        return "image/svg+xml";

    if (!strcasecmp(suffix, ".mp4"))
        return "video/mp4";

    return "text/plain";
}

/* Handle HTTP transaction for static files. */
static bool
handle_static_asset(struct http_transaction *ta, char *basedir)
{
    char fname[PATH_MAX];

    assert (basedir != NULL || !!!"No base directory. Did you specify -R?");
    char *req_path = bufio_offset2ptr(ta->client->bufio, ta->req_path);
    // The code below is vulnerable to an attack.  Can you see
    // which?  Fix it to avoid indirect object reference (IDOR) attacks.
    if (strstr(req_path, "..")) // TODO: Maybe use a strcmp instead?
    {
        return send_error(ta, HTTP_BAD_REQUEST, "Invalid Path.");
    }
    // Normalize /index.html
    if (!strcmp(req_path, "/"))
    {
        snprintf(fname, sizeof fname, "%s/index.html", basedir);
    }
    else {
        snprintf(fname, sizeof fname, "%s%s", basedir, req_path);
    }

    // Determine file size
    struct stat st;
    int rc = stat(fname, &st);
    /* Remove this line once your code handles this case */
    // assert (!(html5_fallback && rc == 0 && S_ISDIR(st.st_mode)));

    if (rc == -1 || S_ISDIR(st.st_mode)) {
        if (html5_fallback) {
            char fallback[PATH_MAX];

            if (!strcmp(req_path, "/")) {
                snprintf(fallback, sizeof fallback, "%s/index.html", basedir);
            } else {
                snprintf(fallback, sizeof fallback, "%s%s.html", basedir, req_path);
            }

            if (stat(fallback, &st) == 0 && !S_ISDIR(st.st_mode)) {
                strcpy(fname, fallback);
            } else {
                snprintf(fallback, sizeof fallback, "%s/200.html", basedir);
                if (stat(fallback, &st) == 0 && !S_ISDIR(st.st_mode)) {
                    strcpy(fname, fallback);
                } else {
                    return send_not_found(ta);
                }
            }
        } else {
            return send_not_found(ta);
        }
    }

    int filefd = open(fname, O_RDONLY);
    if (filefd == -1) {
        return send_not_found(ta);
    }

    ta->resp_status = HTTP_OK;
    http_add_header(&ta->resp_headers, "Content-Type", "%s", guess_mime_type(fname));
    off_t from = 0, to = st.st_size - 1;

    // Apply range logic
    if (ta->has_range) {
        from = ta->range_start;
        if (ta->range_end > 0 && ta->range_end < st.st_size) {
            to = ta->range_end;
        }

        if (from > to || from >= st.st_size) {
            return send_error(ta, HTTP_BAD_REQUEST, "Invalid Rnage");
        }

        ta->resp_status = HTTP_PARTIAL_CONTENT;

        http_add_header(&ta->resp_headers, "Content-Range", "bytes %ld-%ld/%ld", from, to, st.st_size);
    }

    off_t content_length = to + 1 - from; // Content-length for ranges
    add_content_length(&ta->resp_headers, content_length);
    http_add_header(&ta->resp_headers, "Accept-Ranges", "bytes");

    bool success = send_response_header(ta);
    if (!success)
        goto out;

    // sendfile may send fewer bytes than requested, hence the loop
    while (success && from <= to)
        success = bufio_sendfile(ta->client->bufio, filefd, &from, to + 1 - from) > 0;

out:
    close(filefd);
    return success;
}

/* Validate token stored in ta->auth_token_offset/auth_token_len.
 * If valid, sets ta->authenticated = true and ta->jwt = parsed jwt_t*.
 * Returns true on valid token.
 */
const int MAX_TOKEN_LEN = 1024;
static bool validate_jwt_token(struct http_transaction *ta)
{
    if (ta->auth_token_length == 0)
        return false;

    if (!auth_config.initialized || !auth_config.secret)
        return false;

    char *token_str = bufio_offset2ptr(ta->client->bufio, ta->auth_token_offset);
    char token_copy[ta->auth_token_length + 1];
    memcpy(token_copy, token_str, ta->auth_token_length);
    token_copy[ta->auth_token_length] = '\0';

    jwt_t *jwt = NULL;
    int rc = jwt_decode(&jwt, token_copy, 
                        (unsigned char *)auth_config.secret, 
                        auth_config.secret_len);

    if (rc != 0 || jwt == NULL)
        return false;

    time_t exp = jwt_get_grant_int(jwt, "exp");
    time_t now = time(NULL);

    if (exp < now) {
        jwt_free(jwt);
        return false;
    }

    // Store JWT and claims for reuse
    ta->jwt = jwt;
    ta->authenticated = true;

    // Get claims once
    char *claims = jwt_get_grants_json(jwt, NULL);
    if (claims) {
        ta->auth_json = claims;
        ta->auth_json_len = strlen(claims);
    }

    return true;
}

static bool handle_api_login_post(struct http_transaction *ta)
{
    // Early check for cached config
    if (!auth_config.initialized || !auth_config.user_name || 
        !auth_config.user_pass || !auth_config.secret) {
        return send_error(ta, HTTP_INTERNAL_ERROR, "Server misconfigured");
    }

    // Quick body length check
    if (ta->req_content_len <= 0 || ta->req_content_len > 1024) {
        ta->resp_status = HTTP_BAD_REQUEST;
        http_add_header(&ta->resp_headers, "Content-Type", "application/json");
        buffer_append(&ta->resp_body, EMPTY_JSON, EMPTY_JSON_LEN);
        return send_response(ta);
    }

    char *body = bufio_offset2ptr(ta->client->bufio, ta->req_body);
    
    json_error_t error;
    json_t *root = json_loadb(body, ta->req_content_len, 0, &error);
    if (!root) {
        ta->resp_status = HTTP_BAD_REQUEST;
        http_add_header(&ta->resp_headers, "Content-Type", "application/json");
        buffer_append(&ta->resp_body, EMPTY_JSON, EMPTY_JSON_LEN);
        return send_response(ta);
    }

    const char *user = json_string_value(json_object_get(root, "username"));
    const char *pass = json_string_value(json_object_get(root, "password"));

    // Fast credential check using cached values
    if (!user || !pass || 
        strcmp(user, auth_config.user_name) != 0 || 
        strcmp(pass, auth_config.user_pass) != 0) {
        json_decref(root);
        ta->resp_status = HTTP_PERMISSION_DENIED;
        http_add_header(&ta->resp_headers, "Content-Type", "application/json");
        buffer_append(&ta->resp_body, EMPTY_JSON, EMPTY_JSON_LEN);
        return send_response(ta);
    }

    // Create JWT (this is the expensive part we can't avoid)
    jwt_t *out = NULL;
    if (jwt_new(&out) != 0) {
        json_decref(root);
        return send_error(ta, HTTP_INTERNAL_ERROR, "Failed to create token");
    }

    time_t now = time(NULL);
    time_t exp = now + token_expiration_time;

    jwt_add_grant(out, "sub", auth_config.user_name);
    jwt_add_grant_int(out, "iat", now);
    jwt_add_grant_int(out, "exp", exp);

    // Use cached secret and length
    if (jwt_set_alg(out, JWT_ALG_HS256, 
                    (unsigned char *)auth_config.secret, 
                    auth_config.secret_len) != 0) {
        jwt_free(out);
        json_decref(root);
        return send_error(ta, HTTP_INTERNAL_ERROR, "Failed to set alg");
    }

    char *encoded = jwt_encode_str(out);
    if (!encoded) {
        jwt_free(out);
        json_decref(root);
        return send_error(ta, HTTP_INTERNAL_ERROR, "Failed to encode token");
    }

    // Build response body directly in buffer to avoid intermediate allocation
    ta->resp_status = HTTP_OK;
    http_add_header(&ta->resp_headers, "Content-Type", "application/json");

    // Manual JSON construction is faster than json_pack for simple objects
    buffer_appends(&ta->resp_body, "{\"exp\":");
    char exp_str[32];
    int exp_len = snprintf(exp_str, sizeof(exp_str), "%ld", (long)exp);
    buffer_append(&ta->resp_body, exp_str, exp_len);
    
    buffer_appends(&ta->resp_body, ",\"iat\":");
    char iat_str[32];
    int iat_len = snprintf(iat_str, sizeof(iat_str), "%ld", (long)now);
    buffer_append(&ta->resp_body, iat_str, iat_len);
    
    buffer_appends(&ta->resp_body, ",\"sub\":\"");
    buffer_appends(&ta->resp_body, auth_config.user_name);
    buffer_appends(&ta->resp_body, "\"}");

    // Set cookie header
    http_add_header(&ta->resp_headers, "Set-Cookie",
                    "auth_jwt=%s; Path=/; Max-Age=%d; HttpOnly; SameSite=Lax",
                    encoded, token_expiration_time);

    // Cleanup
    free(encoded);
    json_decref(root);
    jwt_free(out);

    return send_response(ta);
}

static bool handle_api_login_get(struct http_transaction *ta)
{
    ta->resp_status = HTTP_OK;
    http_add_header(&ta->resp_headers, "Content-Type", "application/json");

    if (!ta->authenticated) {
        buffer_append(&ta->resp_body, EMPTY_JSON, EMPTY_JSON_LEN);
    } else {
        buffer_append(&ta->resp_body, ta->auth_json, ta->auth_json_len);
    }

    return send_response(ta);
}

static bool handle_api_logout_post(struct http_transaction *ta)
{
    ta->resp_status = HTTP_OK;
    http_add_header(&ta->resp_headers, "Content-Type", "application/json");
    http_add_header(&ta->resp_headers, "Set-Cookie",
                    "auth_jwt=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax");
    buffer_append(&ta->resp_body, EMPTY_JSON, EMPTY_JSON_LEN);
    return send_response(ta);
}

static bool
ends_with(const char *str, const char *suffix)
{
    size_t len1 = strlen(str);
    size_t len2 = strlen(suffix);

    if (len2 > len1)
        return false;

    return strcmp(str + len1 - len2, suffix) == 0;
}

static bool
handle_api_video_get(struct http_transaction *ta)
{
    DIR *dir = opendir(server_root);
    if (!dir)
        return send_error(ta, HTTP_INTERNAL_ERROR, "opendir failed");

    json_t *array = json_array();
    struct dirent *ent;

    while ((ent = readdir(dir)) != NULL) {
        if (!ends_with(ent->d_name, ".mp4"))
            continue;

        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", server_root, ent->d_name);

        struct stat st;
        if (stat(path, &st) == -1)
            continue;

        json_t *obj = json_pack(
            "{s:s, s:I}",
            "name", ent->d_name,
            "size", (json_int_t)st.st_size
        );
        json_array_append_new(array, obj);
    }

    closedir(dir);

    char *json = json_dumps(array, 0);
    json_decref(array);

    ta->resp_status = HTTP_OK;
    http_add_header(&ta->resp_headers, "Content-Type", "application/json");
    buffer_appends(&ta->resp_body, json);

    free(json);
    return send_response(ta);
}


static bool
handle_api(struct http_transaction *ta)
{
    char *req_path = bufio_offset2ptr(ta->client->bufio, ta->req_path);

    /* GET /api/login */
    if (!strcmp(req_path, "/api/login") &&
        ta->req_method == HTTP_GET) {
        return handle_api_login_get(ta);
    }

    /* POST /api/login */
    if (!strcmp(req_path, "/api/login") &&
        ta->req_method == HTTP_POST) {
        return handle_api_login_post(ta);
    }

    /* POST /api/logout */
    if (!strcmp(req_path, "/api/logout") &&
        ta->req_method == HTTP_POST) {
        return handle_api_logout_post(ta);
    }

    /* GET /api/video */
    if (!strcmp(req_path, "/api/video") &&
        ta->req_method == HTTP_GET) {
        return handle_api_video_get(ta);
    }

    return send_error(ta, HTTP_NOT_FOUND, "API not implemented");
}


/* Set up an http client, associating it with a bufio buffer. */
void 
http_setup_client(struct http_client *self, struct bufio *bufio)
{
    self->bufio = bufio;
}

/* Handle a single HTTP transaction.  Returns true on success. */
bool
http_handle_transaction(struct http_client *self)
{
    struct http_transaction ta;
    memset(&ta, 0, sizeof ta);
    ta.client = self;

    if (!http_parse_request(&ta))
        return false;

    if (!http_process_headers(&ta))
        return false;

    if (ta.req_content_len > 0) {
        int rc = bufio_read(self->bufio, ta.req_content_len, &ta.req_body);
        if (rc != ta.req_content_len)
            return false;

        // To see the body, use this:
        // char *body = bufio_offset2ptr(ta.client->bufio, ta.req_body);
        // hexdump(body, ta.req_content_len);
    }

    if (ta.req_method == HTTP_UNKNOWN) {
        return send_error(&ta, HTTP_NOT_IMPLEMENTED, "Method not implemented");
    }

    buffer_init(&ta.resp_headers, 1024);
    http_add_header(&ta.resp_headers, "Server", "CS3214-Personal-Server");
    buffer_init(&ta.resp_body, 0);

    // try to validate JWT once per transaction (if a token was present)
    if (ta.auth_token_length > 0) {
        validate_jwt_token(&ta);
    }

    // Add connection header
    if (ta.close_connection) {
        http_add_header(&ta.resp_headers, "Connection", "close");
    } else {
        http_add_header(&ta.resp_headers, "Connection", "keep-alive");
    }

    // bool rc = false;
    char *req_path = bufio_offset2ptr(ta.client->bufio, ta.req_path);
    if (STARTS_WITH(req_path, "/api")) {
        handle_api(&ta);
    } else
    if (STARTS_WITH(req_path, "/private")) {
        /* not implemented */    
        if (!ta.authenticated) {
            // 403
            ta.resp_status = HTTP_PERMISSION_DENIED;
            http_add_header(&ta.resp_headers, "Content-Type", "text/plain");
            buffer_appends(&ta.resp_body, "Permission Denied.");
            send_response(&ta);
        } else {
            // serve static file
            handle_static_asset(&ta, server_root);
        }
    } else {
        handle_static_asset(&ta, server_root);
    }

    buffer_delete(&ta.resp_headers);
    buffer_delete(&ta.resp_body);

    // return rc;
    return !ta.close_connection;
}
