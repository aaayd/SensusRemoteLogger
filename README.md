# SensusRemoteLogger

> [!NOTE]
> Yes, this is almost entirely written by an LLM. Do with that what you will.

**RemoteLogger** sends the logs of all homebrew apps on a Volvo SPA Sensus head unit to **your own server**, while they are being written. It also
sends logs from a USB stick. After a lost connection or a power cut it goes on where it was.

> [!CAUTION]
> **Installing unofficial software can permanently damage your car's head unit.** This software is provided as is, with no warranty. You use it entirely at your own risk, and the authors accept no responsibility for any damage. This is a beta, and has only been tried in one car so far.
>
> **Leave "Start with the car" off** until the app has worked well in your car for a while. Do not use the app while driving.
>
> Logs can contain private things. They go to the server you enter, and nowhere else. To a server at home they go unencrypted.

> [!IMPORTANT]
> **This project is not affiliated with Volvo in any way**, and **no Volvo VBF files or firmware are included or will be provided.**

## 1. Set up your server

There is no server in the app: everybody uses their own. [tusd](https://github.com/tus/tusd/releases) receives the logs. There are two ways:

| | At home | From anywhere |
|---|---|---|
| Uploads | only while the car is on your home Wi-Fi; until then the logs wait in the car | wherever the car has internet |
| You need | a computer at home with tusd | also a domain name, nginx and open ports |
| Protection | **none**: not encrypted, and anyone on your network can upload to it | HTTPS and a token |

### At home

Start tusd on the computer. The logs are saved in the folder `logs`:

```sh
tusd -port 8080 -upload-dir ./logs -disable-download -disable-termination
```

If the computer's firewall asks, allow it for your home network only. Do not open the port to the internet. Find the computer's address in your
network, such as `192.168.1.20`, and have your router always give it the same one. That is all: go on with [step 2](#2-install-the-app).

**Not yet tried in a car:** whether the car lets an app connect to a computer in your home network is not known.

### From anywhere

You need a Linux computer that is always on, and a domain name that points to it. [nginx](https://nginx.org/) stands in front of tusd for HTTPS and to check
your token, which tusd cannot do by itself.

**Make a token.** It is the password of your car: 16 small letters, a to z. This makes one:

```sh
python3 -c "import secrets, string; print(''.join(secrets.choice(string.ascii_lowercase) for _ in range(16)))"
```

**Start tusd.** The logs are saved in the folder `logs`:

```sh
tusd -host 127.0.0.1 -port 8080 -base-path /files/ -upload-dir ./logs -behind-proxy -disable-download -disable-termination
```

**Set up nginx.** Put this in `/etc/nginx/conf.d/logs.conf`, with your own domain and token:

```nginx
server {
    listen 80;
    server_name logs.example.com;

    location /files/ {
        if ($http_authorization != "Bearer YOUR-TOKEN") { return 401; }

        proxy_pass http://127.0.0.1:8080;
        proxy_http_version 1.1;
        proxy_request_buffering off;
        client_max_body_size 10m;
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-Host $host;
        proxy_set_header X-Forwarded-Proto https;
    }
}
```

**Turn on HTTPS**, with a free certificate from Let's Encrypt. Ports 80 and 443 have to be open to the internet:

```sh
sudo certbot --nginx -d logs.example.com
```

The app only uses port 443, and accepts certificates from Let's Encrypt, Google and GlobalSign.

**Check it.** The first line has to answer `401`, the second `200`:

```sh
curl -s -o /dev/null -w "%{http_code}\n" -X OPTIONS https://logs.example.com/files/
curl -s -o /dev/null -w "%{http_code}\n" -X OPTIONS -H "Tus-Resumable: 1.0.0" -H "Authorization: Bearer YOUR-TOKEN" https://logs.example.com/files/
```

## 2. Install the app

With [Homebrew](https://github.com/aaayd/SPAppstore) on the head unit: open **Homebrew**, find **RemoteLogger** in the list, and install it.

Without Homebrew:

1. Download the `.vbf` from the [latest release](../../releases/latest) and copy it to the **root** of a USB stick formatted as **FAT32**. Remove
   any other `.vbf` files from the stick.
2. Plug the stick into the car. The car offers a **Gracenote** update. That is this app: install it.
3. Leave the stick in, lock the car and leave it for **4-5 minutes**. Then turn the car back on and check that **RemoteLogger** is among your apps.

If the car says that a newer version is installed, [build it yourself](#build-it-yourself) with higher letters.

## 3. Connect the two

1. Open **RemoteLogger**, then **Settings**.
2. **Log server**: enter your domain, such as `logs.example.com`, or at home the computer's address, such as `192.168.1.20`. The app adds the rest
   by itself: `https://` and `/files/`, or at home `http://`, port 8080 and `/files/`.
3. **Token**: enter your 16 letters. At home you need none.

The app says **Connected** when it works. If it does not, it says why.

Leave the app open while it uploads: whether the car also lets it go online when it is closed is not known yet.

## Reading the logs

tusd saves every log as a file with a random name. The file next to it that ends in `.info` says which one it is, such as
`Weather/view.log`. Logs from a USB stick are called `USB-stick/...`.

## Removing it

In **Settings**, turn off **Start with the car** and press **Stop**. Then remove the app in Homebrew. What is on your server stays there.

## Build it yourself

You need Python 3.9 or newer.

```sh
pip install ziglang
python build.py car <XX>
```

Replace `<XX>` with two capital letters, such as `DA`. They must be higher than any you have installed before, or the car refuses the file.
The finished VBF is in `build/car/`.

## Licence

[PolyForm Noncommercial 1.0.0](LICENSE.md): use it, change it and pass it on for any noncommercial purpose. Selling it, or
copies or changed versions of it, is not allowed. The source can be read by anyone, but this is not an "open source" licence.

The code by others keeps its own licences ([THIRD-PARTY.md](THIRD-PARTY.md)).

## Credits

**Thank you** for your work and for sharing it:

* [OpenIHU](https://github.com/x119/OpenIHU)
* **sls13n** ([sensus-sdk](https://github.com/sls13n/sensus-sdk))
* [BearSSL](https://www.bearssl.org/) and [tus](https://tus.io/)

SensusRemoteLogger is an independent project. It is not part of, affiliated with or endorsed by OpenIHU, tus or Volvo Cars.
