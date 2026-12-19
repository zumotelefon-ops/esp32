<?
header("Content-type: image/jpg");
header("Cache-Control: no-store, no-cache, must-revalidate, max-age=0");
header("Cache-Control: post-check=0, pre-check=0", false);
header("Pragma: no-cache");
$dir = 'uploads/'.$_GET['id'].'/';
$files = scandir($dir, SCANDIR_SORT_DESCENDING); // сортировка по убыванию

// удаляем элементы '.' и '..'
$files = array_filter($files, fn($f) => !in_array($f, ['.', '..']));

$lastFile = reset($files); // берёт первый элемент отсортированного по убыванию массива
readfile($dir.$lastFile);
//echo $lastFile;

?>