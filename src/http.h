#ifndef _HTTP_H
#define _HTTP_H

#include <jwt.h>
#include <stdbool.h>

#include "buffer.h"
struct bufio;

enum http_method
{
    HTTP_GET,
    HTTP_POST,
    HTTP_UNKNOWN
};

enum http_version
{
    HTTP_1_0,
    HTTP_1_1
};

enum http_response_status
{
    HTTP_OK = 200,
    HTTP_PARTIAL_CONTENT = 206,
    HTTP_BAD_REQUEST = 400,
    HTTP_PERMISSION_DENIED = 403,
    HTTP_NOT_FOUND = 404,
    HTTP_METHOD_NOT_ALLOWED = 405,
    HTTP_REQUEST_TIMEOUT = 408,
    HTTP_REQUEST_TOO_LONG = 414,
    HTTP_INTERNAL_ERROR = 500,
    HTTP_NOT_IMPLEMENTED = 501,
    HTTP_SERVICE_UNAVAILABLE = 503
};

struct http_transaction
{ // need to add stuff like auth token, req_type, etc.
    // Some data points just point to the offset within the buffer, so use the helper functions
    // Add the auth token and add it to the buffer and store only the offset (space and efficient)
    /* request related fields */
    enum http_method req_method;
    enum http_version req_version;
    size_t req_path;     // expressed as offset into the client's bufio.
    size_t req_body;     // ditto
    int req_content_len; // content length of request body

    /* response related fields */
    enum http_response_status resp_status;
    buffer_t resp_headers;
    buffer_t resp_body;

    struct http_client *client;
    bool close_connection;

    /* Range header parsing fields */
    bool has_range;
    off_t range_start;
    off_t range_end;

    /* Authentication fileds*/
    bool authenticated;
    size_t auth_token_offset;
    size_t auth_token_length;
    jwt_t *jwt;

    char *auth_json;
    size_t auth_json_len;
};

struct http_client
{
    struct bufio *bufio;
};

void http_init_auth_config(void);
void http_setup_client(struct http_client *, struct bufio *bufio);
bool http_handle_transaction(struct http_client *);
void http_add_header(buffer_t *resp, char *key, char *fmt, ...);

#endif /* _HTTP_H */
