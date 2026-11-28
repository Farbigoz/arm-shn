# Развёртывание на целевом ПК (Ubuntu 22.04)

Один раз:

```bash
git clone https://github.com/Farbigoz/arm-shn.git ~/arm-shn
# доступ к USB-реле MP709 без root
sudo cp ~/arm-shn/third_party/mp709/99-mp709.rules /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger
# sudo без пароля только для выдачи права на сырой сокет
echo 'user ALL=(root) NOPASSWD: /usr/sbin/setcap cap_net_raw+ep /home/user/arm-shn/build/arm_shn' | sudo tee /etc/sudoers.d/arm-shn
# служба с автоперезапуском (окно закрыли / программа упала — через 5 с снова)
mkdir -p ~/.config/systemd/user && cp ~/arm-shn/deploy/arm_shn.service ~/.config/systemd/user/
systemctl --user daemon-reload && systemctl --user enable arm_shn.service
~/arm-shn/scripts/update.sh --no-pull
```

Обновление: `~/arm-shn/scripts/update.sh`:

1. `git pull`;
2. сборка (прежний бинарник сохраняется в `build/arm_shn.prev`);
3. автотесты — если не прошли, возвращается прежний бинарник, служба не трогается
   (`--no-tests` — пропустить, когда срочно);
4. `setcap`, установка `deploy/arm_shn.service` (если изменился), перезапуск;
5. 15 с проверки: служба жива и не перезапускалась — иначе откат на прежний бинарник.

Ключ `--no-pull` — пересобрать текущее без `git pull`.

**Конфиг объекта** — вне репозитория: `~/.config/arm-shn/arm-shn.json`. Его создаёт
`update.sh` при первом запуске копией образца `config/arm-shn.json`; дальше правьте только
его (образец в git не трогайте — `git pull` откажет). После правки:
`systemctl --user restart arm_shn`. Ошибка в конфиге видна красной строкой в окне АРМ.

Остановка службы (`systemctl --user stop/restart`, SIGTERM) — штатная: архив дописывается
с индексом, реле выключается.

Журнал службы: `journalctl --user -u arm_shn -f`.

Архив (с v1.1.0 — формат unimon): `/home/user/arm-shn-archive/unimon`, часовые части
`arm-shn_ГГГГ-ММ-ДД_чч-мм-сс.umrec` (сжатие, одна копия кадра HSR), ~0,9 ГБ в сутки.
Старые части удаляются сами по `max_gb` / `retention_days` / `min_free_gb`
(секция `archive` конфига объекта). Открыть: панель воспроизведения АРМ-ШН или
unimon — «Захват → Открыть папку архива…». Проверка файла:
`cmake --build build --target umrec_check && build/umrec_check <файл.umrec>`.
