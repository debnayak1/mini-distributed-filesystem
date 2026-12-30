# Docker

The root `Dockerfile` builds the master, datanode, client, and benchmark binaries.

`docker-compose.yml` starts one master and three datanodes on a private network:

- master advertises `master:9000`
- datanodes advertise their compose service names on port `9100`

Example:

```bash
docker compose up --build
docker compose exec master mdfs --master master:9000 mkdir /demo
echo hello | docker compose exec -T master mdfs --master master:9000 write /demo/hello.txt
docker compose exec master mdfs --master master:9000 cat /demo/hello.txt
```
