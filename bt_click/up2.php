<?php
// proxy.php — веб-прокси: принимает GET/POST, дублирует на roboinapi
// Поддерживает: application/x-www-form-urlencoded, application/json,
// multipart/form-data (включая загрузку файлов, в т.ч. множественную).
set_time_limit(3);
// === Настройки ===
$TARGET_HOST = 'roboinapi.tavridarobotics.online';
$TARGET_PORT = 80;
$TARGET_PATH = '/up2.php';

// Таймаут на запрос к целевому серверу, сек
$TIMEOUT = 3;

// Максимальный размер тела (для не-multipart), байт
$MAX_BODY = 50 * 1024 * 1024; // 50 MB

// === Собираем метод, query и тело входящего запроса ===
$method = $_SERVER['REQUEST_METHOD'];
$query  = $_SERVER['QUERY_STRING'] ?? '';
$body   = '';

$contentType = $_SERVER['CONTENT_TYPE'] ?? '';
$isMultipart = ($method === 'POST' && stripos($contentType, 'multipart/form-data') !== false);

if ($method === 'POST' && !$isMultipart) {
    // Для urlencoded/json и прочих — читаем сырое тело
    $body = file_get_contents('php://input');
    if ($body === false) {
        $body = '';
    }
    if (strlen($body) > $MAX_BODY) {
        http_response_code(413);
        header('Content-Type: text/plain');
        echo 'Payload too large';
        exit;
    }
}

// Для не-POST с телом (PUT/DELETE) — тоже пробрасываем сырое тело
if ($method !== 'POST' && $method !== 'GET' && $method !== 'HEAD') {
    $body = file_get_contents('php://input');
    if ($body === false) {
        $body = '';
    }
}

// === Формируем URL цели ===
$targetUrl = 'http://' . $TARGET_HOST . ':' . $TARGET_PORT . $TARGET_PATH;
if ($query !== '') {
    $targetUrl .= '?' . $query;
}

// === Готовим заголовки для целевого запроса ===
$headers = [
    'Host: ' . $TARGET_HOST,
    'User-Agent: ' . ($_SERVER['HTTP_USER_AGENT'] ?? 'ProxyBot/1.0'),
    'Accept: ' . ($_SERVER['HTTP_ACCEPT'] ?? '*/*'),
    'Connection: close',
];

if (!empty($_SERVER['HTTP_ACCEPT_LANGUAGE'])) {
    $headers[] = 'Accept-Language: ' . $_SERVER['HTTP_ACCEPT_LANGUAGE'];
}
if (!empty($_SERVER['HTTP_ACCEPT_ENCODING'])) {
    $headers[] = 'Accept-Encoding: ' . $_SERVER['HTTP_ACCEPT_ENCODING'];
}
if (!empty($_SERVER['HTTP_AUTHORIZATION'])) {
    $headers[] = 'Authorization: ' . $_SERVER['HTTP_AUTHORIZATION'];
}
if (!empty($_SERVER['HTTP_COOKIE'])) {
    $headers[] = 'Cookie: ' . $_SERVER['HTTP_COOKIE'];
}

// === Отправляем запрос через cURL ===
$ch = curl_init();
curl_setopt($ch, CURLOPT_URL, $targetUrl);
curl_setopt($ch, CURLOPT_CUSTOMREQUEST, $method);
curl_setopt($ch, CURLOPT_HTTPHEADER, $headers);
curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
curl_setopt($ch, CURLOPT_HEADER, true);
curl_setopt($ch, CURLOPT_TIMEOUT, $TIMEOUT);
curl_setopt($ch, CURLOPT_CONNECTTIMEOUT, 10);
curl_setopt($ch, CURLOPT_FOLLOWLOCATION, false);
curl_setopt($ch, CURLOPT_SSL_VERIFYPEER, false);

if ($method === 'POST') {
    if ($isMultipart) {
        // --- multipart/form-data: собираем поля и файлы заново ---
        $postFields = [];

        foreach ($_POST as $k => $v) {
            if (is_array($v)) {
                foreach ($v as $vv) {
                    $postFields[$k . '[]'] = $vv;
                }
            } else {
                $postFields[$k] = $v;
            }
        }

        foreach ($_FILES as $field => $file) {
            if (is_array($file['tmp_name'])) {
                $count = count($file['tmp_name']);
                for ($i = 0; $i < $count; $i++) {
                    if ($file['error'][$i] !== UPLOAD_ERR_OK) continue;
                    if (!is_uploaded_file($file['tmp_name'][$i])) continue;
                    $postFields[$field . '[]'] = new CURLFile(
                        $file['tmp_name'][$i],
                        $file['type'][$i] ?: 'application/octet-stream',
                        $file['name'][$i]
                    );
                }
            } else {
                if ($file['error'] !== UPLOAD_ERR_OK) continue;
                if (!is_uploaded_file($file['tmp_name'])) continue;
                $postFields[$field] = new CURLFile(
                    $file['tmp_name'],
                    $file['type'] ?: 'application/octet-stream',
                    $file['name']
                );
            }
        }

        // cURL сам сгенерирует Content-Type с boundary и Content-Length
        $headers = array_values(array_filter($headers, function ($h) {
            return stripos($h, 'Content-Type:') !== 0
                && stripos($h, 'Content-Length:') !== 0;
        }));
        curl_setopt($ch, CURLOPT_HTTPHEADER, $headers);
        curl_setopt($ch, CURLOPT_POSTFIELDS, $postFields);

    } else {
        // --- обычный POST: urlencoded, json и т.п. ---
        if ($contentType === '') {
            $contentType = 'application/x-www-form-urlencoded';
        }
        $headers[] = 'Content-Type: ' . $contentType;
        $headers[] = 'Content-Length: ' . strlen($body);
        curl_setopt($ch, CURLOPT_HTTPHEADER, $headers);
        curl_setopt($ch, CURLOPT_POSTFIELDS, $body);
    }
} elseif ($method !== 'GET' && $method !== 'HEAD' && $body !== '') {
    if ($contentType !== '') {
        $headers[] = 'Content-Type: ' . $contentType;
    }
    $headers[] = 'Content-Length: ' . strlen($body);
    curl_setopt($ch, CURLOPT_HTTPHEADER, $headers);
    curl_setopt($ch, CURLOPT_POSTFIELDS, $body);
}

$response = curl_exec($ch);

// === Обработка ошибок cURL ===
if ($response === false) {
    $err = curl_error($ch);
    curl_close($ch);
    http_response_code(502);
    header('Content-Type: text/plain');
    echo "Proxy error: $err";
    exit;
}

// === Разделяем заголовки и тело ответа ===
$headerSize = curl_getinfo($ch, CURLINFO_HEADER_SIZE);
$statusCode = curl_getinfo($ch, CURLINFO_HTTP_CODE);
$rawHeaders = substr($response, 0, $headerSize);
$rawBody    = substr($response, $headerSize);
curl_close($ch);

// === Пробрасываем статус ===
http_response_code($statusCode);

// === Пробрасываем заголовки ответа, кроме тех, что мешают ===
// ВАЖНО: content-length НЕ выкидываем — если сервер его прислал, пробросим как есть,
//        а если нет — выставим свой ниже (чтобы PHP не ушёл в chunked).
$skipHeaders = [
    'transfer-encoding',
    'connection',
    'keep-alive',
    // 'content-length' — оставляем!
];

$haveContentLength = false;

foreach (explode("\r\n", $rawHeaders) as $line) {
    if ($line === '' || stripos($line, 'HTTP/') === 0) continue;
    $colon = strpos($line, ':');
    if ($colon === false) continue;
    $name = strtolower(trim(substr($line, 0, $colon)));
    if (in_array($name, $skipHeaders, true)) continue;
    if ($name === 'content-length') $haveContentLength = true;
    header($line, false);
}

// === Всегда явно указываем Content-Length, чтобы PHP не переключался
//     на chunked Transfer-Encoding (это ломало простых клиентов вроде ESP32).
if (!$haveContentLength) {
    header('Content-Length: ' . strlen($rawBody));
}

// === Возвращаем тело ответа ===
echo $rawBody;
?>