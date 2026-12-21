// SlicerStudio - Duet 3 6HC (RepRapFirmware 3 / SBC mode) HTTP client: connect, upload, print, status
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace SlicerStudio.Core;

/// <summary>
/// Talks to a Duet board over the RepRapFirmware HTTP API. Works with Duet 3 6HC in SBC mode
/// (Duet Web Control / DSF on the SBC answers the same API) and with stand-alone Duet boards.
/// Endpoints used: /rr_connect, /rr_gcode, /rr_reply, /rr_upload, /rr_model.
/// </summary>
public sealed class DuetClient : IDisposable
{
    private readonly HttpClient _http;
    private readonly CookieContainer _cookies = new();
    private readonly string _baseUrl;

    public string BaseUrl => _baseUrl;

    public DuetClient(string host, int port = 80)
    {
        _baseUrl = NormalizeHost(host, port);
        var handler = new HttpClientHandler { UseCookies = true, CookieContainer = _cookies };
        _http = new HttpClient(handler) { Timeout = TimeSpan.FromSeconds(20) };
    }

    /// <summary>Turns "192.168.1.50", "http://duet.local", "duet:8080" into a base URL without a trailing slash.</summary>
    public static string NormalizeHost(string? host, int port = 80)
    {
        string h = (host ?? "").Trim();
        if (h.Length == 0) h = "192.168.1.100";
        if (h.StartsWith("http://", StringComparison.OrdinalIgnoreCase) || h.StartsWith("https://", StringComparison.OrdinalIgnoreCase))
        {
            // Keep a full URL as typed; add the port only when none is given.
            if (Uri.TryCreate(h, UriKind.Absolute, out Uri? full))
            {
                if (full.IsDefaultPort && port != 80 && full.Scheme == Uri.UriSchemeHttp)
                    h = "http://" + full.Host + ":" + port + full.PathAndQuery;
                return h.TrimEnd('/');
            }
        }
        h = h.TrimEnd('/');
        if (!h.Contains(':'))
            h += ":" + port;
        return "http://" + h;
    }

    private static int ParseErr(string body)
    {
        string b = body.Trim();
        if (b.StartsWith("{", StringComparison.Ordinal))
        {
            try
            {
                if (JsonNode.Parse(b) is JsonObject o)
                {
                    if (o["err"] is JsonValue ev && ev.TryGetValue(out int err)) return err;
                    if (o["result"] is JsonObject ro && ro["err"] is JsonValue rv && rv.TryGetValue(out int rerr)) return rerr;
                }
            }
            catch (Exception) { }
        }
        return 0;
    }

    private static string Unquote(string s)
    {
        s = s.Trim();
        if (s.Length >= 2 && s[0] == '"' && s[^1] == '"') return s.Substring(1, s.Length - 2);
        return s;
    }

    /// <summary>Starts a session (/rr_connect). The password is optional; leave it empty when none is set.</summary>
    public async Task<(bool Ok, string Message)> ConnectAsync(string? password = null)
    {
        try
        {
            string path = "/rr_connect?password=" + Uri.EscapeDataString(password ?? "") +
                          "&time=" + Uri.EscapeDataString(DateTime.Now.ToString("yyyy-MM-ddTHH:mm:ss"));
            using HttpResponseMessage resp = await _http.GetAsync(_baseUrl + path);
            string body = await resp.Content.ReadAsStringAsync();
            if (!resp.IsSuccessStatusCode)
                return (false, "HTTP " + (int)resp.StatusCode + " " + resp.ReasonPhrase);
            int err = ParseErr(body);
            if (err > 0)
                return (false, "The Duet refused the connection (error " + err + "). Check the password.");
            return (true, "Connected to " + _baseUrl + ".");
        }
        catch (Exception ex)
        {
            return (false, "Cannot reach the Duet at " + _baseUrl + ": " + ex.Message);
        }
    }

    /// <summary>Sends one G-code command (/rr_gcode) and returns the reply (/rr_reply).</summary>
    public async Task<(bool Ok, string Reply)> SendGcodeAsync(string gcode)
    {
        try
        {
            using HttpResponseMessage resp = await _http.GetAsync(_baseUrl + "/rr_gcode?gcode=" + Uri.EscapeDataString(gcode));
            string body = await resp.Content.ReadAsStringAsync();
            if (!resp.IsSuccessStatusCode)
                return (false, "HTTP " + (int)resp.StatusCode + " " + resp.ReasonPhrase);
            int err = ParseErr(body);
            if (err > 0)
                return (false, "Duet error " + err + ": " + body.Trim());
            using HttpResponseMessage rep = await _http.GetAsync(_baseUrl + "/rr_reply");
            string reply = await rep.Content.ReadAsStringAsync();
            return (true, reply.Trim());
        }
        catch (Exception ex)
        {
            return (false, ex.Message);
        }
    }

    /// <summary>Tests the connection with M115 (firmware information).</summary>
    public async Task<(bool Ok, string Message)> TestAsync(string? password = null)
    {
        var conn = await ConnectAsync(password);
        if (!conn.Ok) return conn;
        var m115 = await SendGcodeAsync("M115");
        if (!m115.Ok) return (false, m115.Reply);
        string info = string.IsNullOrWhiteSpace(m115.Reply) ? "M115 sent. The Duet answered." : "Firmware: " + m115.Reply.Replace("\n", " ").Replace("\r", "");
        return (true, info);
    }

    /// <summary>Uploads a local G-code file to a folder on the Duet (default 0:/gcodes).</summary>
    public async Task<(bool Ok, string Message)> UploadAsync(string localFile, string remoteDir = "0:/gcodes")
    {
        try
        {
            if (!File.Exists(localFile))
                return (false, "File not found: " + localFile);
            string name = Path.GetFileName(localFile);
            string remote = remoteDir.TrimEnd('/') + "/" + name;
            byte[] bytes = await File.ReadAllBytesAsync(localFile);
            using var form = new MultipartFormDataContent();
            var content = new ByteArrayContent(bytes);
            content.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");
            form.Add(content, "file", name);
            using HttpResponseMessage resp = await _http.PostAsync(_baseUrl + "/rr_upload?name=" + Uri.EscapeDataString(remote), form);
            string body = await resp.Content.ReadAsStringAsync();
            if (!resp.IsSuccessStatusCode)
                return (false, "Upload failed: HTTP " + (int)resp.StatusCode + " " + resp.ReasonPhrase);
            int err = ParseErr(body);
            if (err > 0)
                return (false, "Upload failed: Duet error " + err + " (" + body.Trim() + ")");
            return (true, remote);
        }
        catch (Exception ex)
        {
            return (false, "Upload failed: " + ex.Message);
        }
    }

    /// <summary>Uploads a G-code file and starts it with M32.</summary>
    public async Task<(bool Ok, string Message)> UploadAndPrintAsync(string localFile, string remoteDir = "0:/gcodes")
    {
        var up = await UploadAsync(localFile, remoteDir);
        if (!up.Ok) return up;
        string remote = up.Message;
        var start = await SendGcodeAsync("M32 \"" + remote + "\"");
        if (!start.Ok) return (false, "Uploaded to " + remote + ", but print start failed: " + start.Reply);
        return (true, "Uploaded to " + remote + " and started. " + start.Reply);
    }

    /// <summary>Reads the print state (idle / printing / paused, ...) from the object model.</summary>
    public async Task<(bool Ok, string Status)> GetStatusAsync()
    {
        try
        {
            using HttpResponseMessage resp = await _http.GetAsync(_baseUrl + "/rr_model?key=state.status");
            if (!resp.IsSuccessStatusCode)
                return (false, "HTTP " + (int)resp.StatusCode);
            string body = await resp.Content.ReadAsStringAsync();
            int key = body.IndexOf("\"state.status\"", StringComparison.Ordinal);
            if (key >= 0)
            {
                int colon = body.IndexOf(':', key);
                if (colon > key)
                {
                    string rest = body.Substring(colon + 1).Trim();
                    if (rest.StartsWith("\"", StringComparison.Ordinal))
                    {
                        int end = rest.IndexOf('"', 1);
                        if (end > 1) return (true, rest.Substring(1, end - 1));
                    }
                    return (true, Unquote(rest.TrimEnd('}', ' ')));
                }
            }
            return (true, body.Trim());
        }
        catch (Exception ex)
        {
            return (false, ex.Message);
        }
    }

    public void Dispose() => _http.Dispose();
}
