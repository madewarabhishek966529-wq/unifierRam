using System;
using System.Buffers.Binary;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using UnifierRam.Desktop.Models;

namespace UnifierRam.Desktop.Services;

internal sealed class ServicePipeClient
{
    private const uint IpcMagic = 0x5552414Du; // 'URAM'
    private const ushort ProtocolVersion = 1;
    private const int HeaderBytes = 12;
    private const int MaxPayloadBytes = 16384;
    private const string DefaultPipeName = "unifierRam_telemetry_v1";

    private enum IpcCommand : ushort
    {
        Ping = 1,
        GetSnapshot = 2,
        GetProfile = 3,
        SetProfile = 4
    }

    public async Task<(bool Ok, ServiceSnapshotDto? Snapshot, string Error)> TryGetSnapshotAsync(
        CancellationToken ct)
    {
        var (ok, status, payload, error) = await SendAsync(IpcCommand.GetSnapshot, string.Empty, ct);
        if (!ok || status != 0)
        {
            return (false, null, error);
        }

        try
        {
            var dto = JsonSerializer.Deserialize<ServiceSnapshotDto>(payload);
            return dto is not null && dto.Available
                ? (true, dto, string.Empty)
                : (false, null, "Service reported no snapshot yet.");
        }
        catch (JsonException ex)
        {
            return (false, null, $"Invalid IPC JSON: {ex.Message}");
        }
    }

    public Task<(bool Ok, ushort Status, string Payload, string Error)> TrySetProfileAsync(
        string profileName,
        CancellationToken ct) =>
        SendAsync(IpcCommand.SetProfile, profileName, ct);

    private static async Task<(bool Ok, ushort Status, string Payload, string Error)> SendAsync(
        IpcCommand command,
        string payload,
        CancellationToken ct)
    {
        byte[] payloadBytes = Encoding.UTF8.GetBytes(payload);
        if (payloadBytes.Length > MaxPayloadBytes)
        {
            return (false, 3, string.Empty, "Payload exceeds 16 KiB limit.");
        }

        byte[] requestFrame = new byte[HeaderBytes + payloadBytes.Length];
        BinaryPrimitives.WriteUInt32LittleEndian(requestFrame.AsSpan(0, 4), IpcMagic);
        BinaryPrimitives.WriteUInt16LittleEndian(requestFrame.AsSpan(4, 2), ProtocolVersion);
        BinaryPrimitives.WriteUInt16LittleEndian(requestFrame.AsSpan(6, 2), (ushort)command);
        BinaryPrimitives.WriteUInt32LittleEndian(requestFrame.AsSpan(8, 4), (uint)payloadBytes.Length);
        payloadBytes.CopyTo(requestFrame.AsSpan(HeaderBytes));

        try
        {
            using var pipe = new NamedPipeClientStream(
                ".",
                DefaultPipeName,
                PipeDirection.InOut,
                PipeOptions.Asynchronous);

            await pipe.ConnectAsync(500, ct);
            await pipe.WriteAsync(requestFrame, ct);
            await pipe.FlushAsync(ct);

            byte[] respHeader = new byte[HeaderBytes];
            if (!await ReadExactAsync(pipe, respHeader, ct))
            {
                return (false, 7, string.Empty, "Truncated IPC response header.");
            }

            uint magic = BinaryPrimitives.ReadUInt32LittleEndian(respHeader.AsSpan(0, 4));
            ushort version = BinaryPrimitives.ReadUInt16LittleEndian(respHeader.AsSpan(4, 2));
            ushort status = BinaryPrimitives.ReadUInt16LittleEndian(respHeader.AsSpan(6, 2));
            uint respLen = BinaryPrimitives.ReadUInt32LittleEndian(respHeader.AsSpan(8, 4));

            if (magic != IpcMagic || version != ProtocolVersion || respLen > MaxPayloadBytes)
            {
                return (false, 1, string.Empty, "Invalid IPC response header.");
            }

            if (respLen == 0)
            {
                return (true, status, string.Empty, string.Empty);
            }

            byte[] respPayload = new byte[respLen];
            if (!await ReadExactAsync(pipe, respPayload, ct))
            {
                return (false, 7, string.Empty, "Truncated IPC response payload.");
            }

            return (true, status, Encoding.UTF8.GetString(respPayload), string.Empty);
        }
        catch (Exception ex)
        {
            return (false, 7, string.Empty, ex.Message);
        }
    }

    private static async Task<bool> ReadExactAsync(
        NamedPipeClientStream pipe,
        byte[] buffer,
        CancellationToken ct)
    {
        int offset = 0;
        while (offset < buffer.Length)
        {
            int read = await pipe.ReadAsync(buffer.AsMemory(offset), ct);
            if (read <= 0)
            {
                return false;
            }
            offset += read;
        }
        return true;
    }
}
